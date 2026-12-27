/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "discordpresence.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QThreadPool>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

#include <KFileMetaData/Properties>

#include "discordipc.h"
#include "discordsettings.h"
#include "logging/_general.h"
#include "metadatalookup.h"
#include "miscutils.h"
#include "vlcitem.h"

using namespace Qt::StringLiterals;

namespace
{
constexpr int UpdateIntervalMs = 2000;
constexpr int MaxActivityTextLength = 128;
const char ProjectUrl[] = "https://github.com/Sectorfive03/Runa";

// Discord snowflake application ids are 17-20 digits today; accept a slightly
// wider range so future ids keep working, and reject obvious typos before we
// bother talking to Discord at all.
bool isValidClientId(const QString &clientId)
{
    const QString trimmed = clientId.trimmed();
    if (trimmed.size() < 15 || trimmed.size() > 25) {
        return false;
    }
    for (const QChar c : trimmed) {
        if (!c.isDigit()) {
            return false;
        }
    }
    return true;
}

// Discord requires details/state to be between 2 and 128 characters.
QString fitText(QString text)
{
    text = text.simplified();
    if (text.isEmpty()) {
        return {};
    }
    if (text.size() > MaxActivityTextLength) {
        text = text.left(MaxActivityTextLength - 1) + QChar(0x2026);
    }
    if (text.size() < 2) {
        text += u' ';
    }
    return text;
}

QString youtubeVideoId(const QUrl &url)
{
    const QString host = url.host().toLower();
    QString id;

    if (host == u"youtu.be"_s) {
        id = url.path().section(u'/', 1, 1);
    } else if (host.endsWith(u"youtube.com"_s) || host.endsWith(u"youtube-nocookie.com"_s)) {
        const QString path = url.path();
        if (path == u"/watch"_s) {
            id = QUrlQuery(url).queryItemValue(u"v"_s);
        } else if (path.startsWith(u"/shorts/"_s) || path.startsWith(u"/embed/"_s) || path.startsWith(u"/live/"_s)) {
            id = path.section(u'/', 2, 2);
        }
    }

    if (id.size() != 11) {
        return {};
    }
    for (const QChar c : id) {
        if (!c.isLetterOrNumber() && c != u'_' && c != u'-') {
            return {};
        }
    }
    return id;
}
} // namespace

DiscordPresence::DiscordPresence(QObject *parent)
    : QObject(parent)
    , m_ipc(new DiscordIpc(this))
    , m_lookup(new MetadataLookup(this))
{
    m_updateTimer.setSingleShot(true);
    m_updateTimer.setInterval(UpdateIntervalMs);
    m_seekTimer.setSingleShot(true);
    m_seekTimer.setInterval(1000);
    m_reconnectTimer.setInterval(15000);

    connect(&m_updateTimer, &QTimer::timeout, this, &DiscordPresence::sendActivity);
    connect(&m_seekTimer, &QTimer::timeout, this, &DiscordPresence::sendActivity);

    // Online enrichment (IMDb / Deezer). The lookup is asynchronous; when it
    // finds something the activity is refreshed right away.
    connect(m_lookup, &MetadataLookup::finished, this, [this](const OnlineMetadata &metadata) {
        if (!m_player) {
            return;
        }
        m_online = metadata;
        qCDebug(RunaplayerGeneral) << "Online metadata:" << metadata.source << metadata.title << metadata.year
                                   << metadata.artist << metadata.album << metadata.imageUrl;
        scheduleUpdate(0);
    });

    // Discord may be started after Runa (or restarted), so keep looking for
    // it while Rich Presence is enabled.
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this]() {
        if (!m_connected && !m_connecting && isValidClientId(m_activeClientId)) {
            connectClient();
        }
    });

    connect(m_ipc, &DiscordIpc::ready, this, [this]() {
        m_connecting = false;
        m_hasError = false;
        // Discord does not remember the activity across connections, so the
        // next update has to be sent even if it is identical to the last one.
        m_lastActivityValid = false;
        m_activityVisible = false;
        setStatus(tr("Connected"), true);
        scheduleUpdate(0);
    });
    connect(m_ipc, &DiscordIpc::unavailable, this, [this]() {
        m_connecting = false;
        m_hasError = false;
        m_activityVisible = false;
        m_lastActivityValid = false;
        setStatus(tr("Discord is not running"), false);
    });
    connect(m_ipc, &DiscordIpc::failed, this, [this](const QString &reason) {
        m_connecting = false;
        m_hasError = true;
        m_activityVisible = false;
        m_lastActivityValid = false;
        setStatus(tr("Error: %1").arg(reason), false);
    });

    connect(DiscordSettings::self(), &DiscordSettings::EnabledChanged, this, &DiscordPresence::applySettings);
    connect(DiscordSettings::self(), &DiscordSettings::ClientIdChanged, this, &DiscordPresence::applySettings);
    connect(DiscordSettings::self(), &DiscordSettings::ShowWhenPausedChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(DiscordSettings::self(), &DiscordSettings::ShowProgressChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(DiscordSettings::self(), &DiscordSettings::ShowArtworkChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(DiscordSettings::self(), &DiscordSettings::ShowLinkButtonChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(DiscordSettings::self(), &DiscordSettings::ShowMetadataButtonChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(DiscordSettings::self(), &DiscordSettings::OnlineMetadataChanged, this, [this]() {
        if (!DiscordSettings::onlineMetadata()) {
            m_lookup->cancel();
            m_online = {};
            m_onlineRequested = false;
            m_onlineUrl.clear();
        } else {
            startOnlineLookup();
        }
        scheduleUpdate(0);
    });

    if (QCoreApplication::instance()) {
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
            stopConnection();
        });
    }

    applySettings();
}

DiscordPresence::~DiscordPresence()
{
    stopConnection();
}

VlcItem *DiscordPresence::player() const
{
    return m_player;
}

void DiscordPresence::setPlayer(VlcItem *player)
{
    if (m_player == player) {
        return;
    }
    if (m_player) {
        disconnect(m_player, nullptr, this, nullptr);
    }
    m_player = player;
    Q_EMIT playerChanged();

    if (!m_player) {
        return;
    }

    connect(m_player, &VlcItem::currentUrlChanged, this, [this]() {
        m_title.clear();
        m_artist.clear();
        m_album.clear();
        m_online = {};
        m_onlineUrl.clear();
        m_onlineRequested = false;
        m_metadataFinished = false;
        m_lookup->cancel();
        fetchMetadata(m_player->currentUrl());
        scheduleUpdate(0);
    });
    connect(m_player, &VlcItem::mediaTitleChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(m_player, &VlcItem::fileStarted, this, [this]() {
        scheduleUpdate(0);
        // Safety net: the player can start before the metadata callback ran.
        if (m_metadataFinished) {
            startOnlineLookup();
        }
    });
    connect(m_player, &VlcItem::playbackStateChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(m_player, &VlcItem::durationChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(m_player, &VlcItem::playbackSpeedChanged, this, [this]() {
        scheduleUpdate(0);
    });
    connect(m_player, &VlcItem::positionChanged, this, [this]() {
        // Discord counts the progress bar down on its own from the timestamps
        // we send. When the position jumps away from that prediction the user
        // seeked, so refresh the timestamps once seeking settles.
        if (!m_activityVisible || !m_sentPlaying || !DiscordSettings::showProgress()) {
            return;
        }
        if (m_player->playbackState() != VlcItem::PlaybackState::Playing) {
            return;
        }
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const double elapsed = double(now - m_sentAtMs) / 1000.0;
        const double expected = m_sentPosition + elapsed * std::max(0.1, m_sentRate);
        if (std::abs(m_player->position() - expected) > 2.5) {
            m_seekTimer.start();
        }
    });

    // The player is usually already set up when the QML singleton is created,
    // so pick up whatever it has loaded already.
    if (!m_player->currentUrl().isEmpty()) {
        m_metadataFinished = false;
        fetchMetadata(m_player->currentUrl());
        scheduleUpdate(0);
    }

    applySettings();
}

bool DiscordPresence::isConnected() const
{
    return m_connected;
}

QString DiscordPresence::status() const
{
    return m_status;
}

QVariantMap DiscordPresence::activityPreview() const
{
    return m_preview;
}

void DiscordPresence::setStatus(const QString &status, bool connected)
{
    if (m_status == status && m_connected == connected) {
        return;
    }
    m_status = status;
    m_connected = connected;
    Q_EMIT statusChanged();
}

void DiscordPresence::applySettings()
{
    const bool enabled = DiscordSettings::enabled();
    const QString clientId = DiscordSettings::clientId().trimmed();

    if (!enabled) {
        stopConnection();
        m_activeClientId.clear();
        m_lookup->cancel();
        m_online = {};
        m_onlineRequested = false;
        m_onlineUrl.clear();
        updatePreview({});
        setStatus(tr("Disabled"), false);
        return;
    }
    if (!isValidClientId(clientId)) {
        stopConnection();
        m_activeClientId.clear();
        updatePreview({});
        setStatus(tr("Enter a valid Discord Application ID"), false);
        return;
    }

    if (clientId != m_activeClientId) {
        // Different application: drop the old connection and start over.
        stopConnection();
        m_activeClientId = clientId;
        connectClient();
    } else if (!m_connected && !m_connecting) {
        connectClient();
    } else if (m_connected) {
        scheduleUpdate(0);
    }

    if (!m_reconnectTimer.isActive()) {
        m_reconnectTimer.start();
    }
    startOnlineLookup();
}

void DiscordPresence::connectClient()
{
    if (m_activeClientId.isEmpty()) {
        return;
    }
    m_connecting = true;
    // Keep showing an error while silently retrying in the background.
    if (!m_hasError) {
        setStatus(tr("Connecting…"), false);
    }
    m_ipc->connectToDiscord(m_activeClientId);
}

void DiscordPresence::stopConnection()
{
    m_reconnectTimer.stop();
    m_updateTimer.stop();
    m_seekTimer.stop();
    m_connecting = false;
    m_sendTimes.clear();
    if (m_ipc->isReady()) {
        m_ipc->clearActivity();
    }
    m_ipc->disconnectFromDiscord();
    m_activityVisible = false;
    m_lastActivityValid = false;
    m_lastActivity = {};
}

void DiscordPresence::fetchMetadata(const QUrl &url)
{
    const int request = ++m_metadataRequest;
    if (!url.isLocalFile()) {
        m_metadataFinished = true;
        startOnlineLookup();
        return;
    }

    QPointer<DiscordPresence> self(this);
    QThreadPool::globalInstance()->start([self, url, request]() {
        QString title;
        QString artist;
        QString album;
        const auto metadata = MiscUtils::metadata(url, KFileMetaData::ExtractionResult::ExtractMetaData);
        if (metadata.has_value()) {
            const auto &properties = metadata->properties;
            title = properties.value(KFileMetaData::Property::Title).toString().simplified();
            artist = properties.value(KFileMetaData::Property::Artist).toString().simplified();
            if (artist.isEmpty()) {
                artist = properties.value(KFileMetaData::Property::AlbumArtist).toString().simplified();
            }
            album = properties.value(KFileMetaData::Property::Album).toString().simplified();
        }
        QMetaObject::invokeMethod(self, [self, request, title, artist, album]() {
            if (!self || request != self->m_metadataRequest) {
                return;
            }
            self->m_title = title;
            self->m_artist = artist;
            self->m_album = album;
            self->m_metadataFinished = true;
            self->startOnlineLookup();
            self->scheduleUpdate(0);
        });
    });
}

void DiscordPresence::startOnlineLookup()
{
    if (!DiscordSettings::enabled() || !DiscordSettings::onlineMetadata() || !m_player) {
        return;
    }
    const QUrl url = m_player->currentUrl();
    if (url.isEmpty() || !url.isLocalFile()) {
        return;
    }
    if (m_onlineRequested && m_onlineUrl == url.toString()) {
        // Already looking this file up (or it has no online match).
        return;
    }
    m_onlineRequested = true;
    m_onlineUrl = url.toString();
    m_online = {};
    const bool videoHint = m_player->isVideo() || m_player->videoWidth() > 0;
    m_lookup->lookup(url, videoHint, m_title, m_artist, m_album, m_player->duration());
}

QString DiscordPresence::metadataLinkLabel() const
{
    switch (m_online.kind) {
    case OnlineMetadata::Kind::Movie:
    case OnlineMetadata::Kind::Series:
        return tr("View on IMDb");
    case OnlineMetadata::Kind::Music:
        return tr("Listen on Deezer");
    case OnlineMetadata::Kind::None:
        break;
    }
    return {};
}

void DiscordPresence::updatePreview(const QJsonObject &activity)
{
    QVariantMap preview;
    preview.insert(u"hasActivity"_s, !activity.isEmpty());
    if (!activity.isEmpty()) {
        const QJsonObject assets = activity.value(u"assets"_s).toObject();
        preview.insert(u"details"_s, activity.value(u"details"_s).toString());
        preview.insert(u"state"_s, activity.value(u"state"_s).toString());
        preview.insert(u"largeImage"_s, assets.value(u"large_image"_s).toString());
        preview.insert(u"largeText"_s, assets.value(u"large_text"_s).toString());
        preview.insert(u"smallImage"_s, assets.value(u"small_image"_s).toString());
        preview.insert(u"smallText"_s, assets.value(u"small_text"_s).toString());
        preview.insert(u"playing"_s, assets.value(u"small_image"_s).toString() == u"play"_s);
        preview.insert(u"hasProgress"_s, activity.contains(u"timestamps"_s));
        const bool hasOnline = m_online.isValid();
        preview.insert(u"source"_s, hasOnline ? m_online.source : QString());
        preview.insert(u"title"_s, hasOnline ? m_online.title : QString());
        preview.insert(u"rating"_s, hasOnline ? m_online.imdbRating : QString());
        const bool showMetadataLink = hasOnline && DiscordSettings::showMetadataButton() && !m_online.pageUrl.isEmpty();
        preview.insert(u"linkLabel"_s, showMetadataLink ? metadataLinkLabel() : QString());
        preview.insert(u"linkUrl"_s, showMetadataLink ? m_online.pageUrl : QString());
    }
    if (preview == m_preview) {
        return;
    }
    m_preview = preview;
    Q_EMIT previewChanged();
}

void DiscordPresence::scheduleUpdate(int delayMs)
{
    if (!DiscordSettings::enabled() || !isValidClientId(m_activeClientId)) {
        return;
    }
    if (m_updateTimer.isActive() && m_updateTimer.remainingTime() <= delayMs) {
        return;
    }
    m_updateTimer.start(delayMs);
}

void DiscordPresence::sendActivity()
{
    if (!DiscordSettings::enabled() || !isValidClientId(m_activeClientId)) {
        return;
    }

    // Build the activity even while Discord is still connecting so the
    // preview in the settings page is live.
    const QJsonObject activity = buildActivity();
    updatePreview(activity);

    if (!m_ipc->isReady()) {
        if (!m_connecting) {
            connectClient();
        }
        return; // ready() schedules a new update
    }

    if (activity.isEmpty() && !m_lastActivityValid) {
        return;
    }
    if (!activity.isEmpty() && m_lastActivityValid && activity == m_lastActivity) {
        return; // Discord already shows exactly this.
    }

    // Discord accepts 5 SET_ACTIVITY commands per 20 seconds. When the window
    // is full, retry once the oldest command has expired.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    while (!m_sendTimes.isEmpty() && now - m_sendTimes.first() >= 20000) {
        m_sendTimes.removeFirst();
    }
    if (m_sendTimes.size() >= 5) {
        scheduleUpdate(int(20000 - (now - m_sendTimes.first()) + 50));
        return;
    }

    if (activity.isEmpty()) {
        m_ipc->clearActivity();
        m_sendTimes.append(now);
        m_activityVisible = false;
        m_lastActivityValid = false;
        m_lastActivity = {};
        return;
    }

    m_ipc->setActivity(activity);
    m_sendTimes.append(now);
    m_lastActivity = activity;
    m_lastActivityValid = true;
    m_activityVisible = true;
    m_sentPlaying = m_player && m_player->playbackState() == VlcItem::PlaybackState::Playing;
    m_sentPosition = m_player ? m_player->position() : 0.0;
    m_sentRate = m_player ? std::max(0.1, m_player->playbackSpeed()) : 1.0;
    m_sentAtMs = now;
}

QString DiscordPresence::largeImage() const
{
    if (!DiscordSettings::showArtwork() || !m_player) {
        return {};
    }

    // YouTube thumbnails are public URLs, and Discord accepts an external
    // https image as the large image.
    const QString videoId = youtubeVideoId(m_player->currentUrl());
    if (!videoId.isEmpty()) {
        return u"https://i.ytimg.com/vi/%1/hqdefault.jpg"_s.arg(videoId);
    }

    // Poster (IMDb/Cinemeta) or album cover (Deezer) found online.
    if (m_online.isValid() && m_online.imageUrl.startsWith(u"http"_s)) {
        return m_online.imageUrl;
    }

    // Fall back to an art asset of the Discord application. The key is "runa";
    // if the application has no such asset Discord simply shows no image.
    return u"runa"_s;
}

QJsonObject DiscordPresence::buildActivity() const
{
    if (!m_player) {
        return {};
    }

    const auto playbackState = m_player->playbackState();
    const bool playing = playbackState == VlcItem::PlaybackState::Playing;
    const bool paused = playbackState == VlcItem::PlaybackState::Paused;
    if (!playing && !paused) {
        return {};
    }
    if (paused && !DiscordSettings::showWhenPaused()) {
        return {};
    }

    const QUrl url = m_player->currentUrl();
    const bool online = m_online.isValid();
    const bool onlineVideo = online && (m_online.kind == OnlineMetadata::Kind::Movie || m_online.kind == OnlineMetadata::Kind::Series);
    const bool onlineMusic = online && m_online.kind == OnlineMetadata::Kind::Music;
    const bool isVideo = m_player->isVideo() || m_player->videoWidth() > 0;

    // Title: local tag first, then online title (much nicer than a release
    // filename), then the player's title and finally the filename.
    QString title = m_title;
    if (title.isEmpty() && onlineMusic) {
        title = m_online.title;
    }
    if (title.isEmpty() && onlineVideo) {
        title = m_online.title;
    }
    if (title.isEmpty()) {
        title = m_player->mediaTitle().simplified();
    }
    if (title.isEmpty() && url.isLocalFile()) {
        title = QFileInfo(url.toLocalFile()).completeBaseName();
    }
    if (title.isEmpty()) {
        title = url.fileName();
    }

    // Online music info fills in whatever the tags do not have.
    QString artist = m_artist;
    QString album = m_album;
    if (onlineMusic) {
        if (artist.isEmpty()) {
            artist = m_online.artist;
        }
        if (album.isEmpty()) {
            album = m_online.album;
        }
    }
    const bool hasMusicTags = !artist.isEmpty() || !album.isEmpty();

    QString displayTitle = title;
    if (onlineVideo && !m_online.year.isEmpty() && !displayTitle.contains(m_online.year)) {
        displayTitle = u"%1 (%2)"_s.arg(displayTitle, m_online.year);
    }

    QString subTitle;
    if (!artist.isEmpty() && !album.isEmpty()) {
        subTitle = u"%1 • %2"_s.arg(artist, album);
    } else if (!artist.isEmpty()) {
        subTitle = artist;
    } else if (!album.isEmpty()) {
        subTitle = album;
    } else if (onlineVideo) {
        QStringList parts;
        if (paused) {
            parts.append(tr("Paused"));
        }
        if (!m_online.imdbRating.isEmpty()) {
            parts.append(tr("IMDb %1").arg(m_online.imdbRating));
        }
        if (!m_online.genres.isEmpty()) {
            parts.append(m_online.genres.mid(0, 2).join(u", "_s));
        }
        if (parts.isEmpty()) {
            parts.append(m_online.kind == OnlineMetadata::Kind::Series ? tr("TV Series") : tr("Movie"));
        }
        subTitle = parts.join(u" • "_s);
    } else if (isVideo) {
        subTitle = paused ? tr("Paused") : tr("Watching");
    } else {
        subTitle = paused ? tr("Paused") : tr("Listening");
    }

    QJsonObject activity;
    const QString details = fitText(displayTitle);
    if (!details.isEmpty()) {
        activity.insert(u"details"_s, details);
    }
    const QString state = fitText(subTitle);
    if (!state.isEmpty()) {
        activity.insert(u"state"_s, state);
    }

    // Watched progress: Discord computes the elapsed/remaining time from
    // these timestamps. While paused they are omitted so the bar does not
    // keep running.
    const double position = m_player->position();
    const double duration = m_player->duration();
    if (DiscordSettings::showProgress() && playing && duration > 1.0 && position >= 0.0 && position < duration) {
        const double rate = std::max(0.1, m_player->playbackSpeed());
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const qint64 start = now - qint64(position / rate);
        const qint64 end = start + qint64(duration / rate);
        if (end > now) {
            activity.insert(u"timestamps"_s,
                            QJsonObject{
                                {u"start"_s, start},
                                {u"end"_s, end},
                            });
        }
    }

    QJsonObject assets;
    const QString image = largeImage();
    if (!image.isEmpty()) {
        assets.insert(u"large_image"_s, image);
        QString largeText = displayTitle;
        if (!onlineVideo) {
            if (!album.isEmpty()) {
                largeText = artist.isEmpty() ? album : u"%1 \u2014 %2"_s.arg(album, artist);
            } else if (hasMusicTags) {
                largeText = title;
            }
        }
        assets.insert(u"large_text"_s, fitText(largeText));
    }
    assets.insert(u"small_image"_s, playing ? u"play"_s : u"pause"_s);
    assets.insert(u"small_text"_s, playing ? tr("Playing") : tr("Paused"));
    activity.insert(u"assets"_s, assets);

    QJsonArray buttons;
    if (online && DiscordSettings::showMetadataButton() && !m_online.pageUrl.isEmpty() && !metadataLinkLabel().isEmpty()) {
        buttons.append(QJsonObject{
            {u"label"_s, metadataLinkLabel()},
            {u"url"_s, m_online.pageUrl},
        });
    }
    if (DiscordSettings::showLinkButton()) {
        buttons.append(QJsonObject{
            {u"label"_s, tr("Runa Player")},
            {u"url"_s, QString::fromLatin1(ProjectUrl)},
        });
    }
    if (!buttons.isEmpty()) {
        activity.insert(u"buttons"_s, buttons);
    }

    return activity;
}

#include "moc_discordpresence.cpp"
