/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "metadatalookup.h"

#include <QDate>
#include <QDebug>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrlQuery>

#include <algorithm>

#include "logging/_general.h"

using namespace Qt::StringLiterals;

namespace
{
constexpr int RequestTimeoutMs = 8000;
constexpr double MinVideoTitleScore = 0.55;
constexpr double MinMusicTitleScore = 0.60;

bool isSeriesQid(const QString &qid)
{
    return qid == u"tvSeries"_s || qid == u"tvMiniSeries"_s || qid == u"tvSpecial"_s || qid == u"tvEpisode"_s;
}

// Lowercase, strip punctuation and collapse whitespace so titles can be
// compared regardless of how a release was named.
QString normalizedTitle(const QString &text)
{
    QString out;
    out.reserve(text.size());
    bool pendingSpace = false;
    for (const QChar c : text) {
        if (c.isLetterOrNumber()) {
            if (pendingSpace && !out.isEmpty()) {
                out.append(u' ');
            }
            out.append(c.toLower());
            pendingSpace = false;
        } else {
            pendingSpace = true;
        }
    }
    return out;
}

// Levenshtein-based similarity, with a token coverage floor so "The Matrix"
// still matches "Matrix" well.
double titleScore(const QString &a, const QString &b)
{
    const QString na = normalizedTitle(a);
    const QString nb = normalizedTitle(b);
    if (na.isEmpty() || nb.isEmpty()) {
        return 0.0;
    }
    if (na == nb) {
        return 1.0;
    }

    const int n = int(na.size());
    const int m = int(nb.size());
    QList<int> previous(m + 1);
    QList<int> current(m + 1);
    for (int j = 0; j <= m; ++j) {
        previous[j] = j;
    }
    for (int i = 1; i <= n; ++i) {
        current[0] = i;
        for (int j = 1; j <= m; ++j) {
            const int cost = na.at(i - 1) == nb.at(j - 1) ? 0 : 1;
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, previous[j - 1] + cost});
        }
        previous.swap(current);
    }
    const double levenshtein = 1.0 - double(previous[m]) / double(std::max(n, m));

    const QStringList aTokens = na.split(u' ', Qt::SkipEmptyParts);
    const QStringList bTokens = nb.split(u' ', Qt::SkipEmptyParts);
    int matched = 0;
    for (const QString &token : aTokens) {
        if (bTokens.contains(token)) {
            ++matched;
        }
    }
    const double coverage = double(matched) / double(std::max(aTokens.size(), bTokens.size()));
    return std::max(levenshtein, coverage * 0.95);
}

QString cleanTitle(QString text)
{
    static const QRegularExpression leading(uR"(^[\s\-_()\[\]{}]+)"_s);
    static const QRegularExpression trailing(uR"([\s\-_()\[\]{}]+$)"_s);
    text.remove(leading);
    text.remove(trailing);
    return text.simplified();
}

struct ParsedName {
    QString title;
    QString artist;
    QString year;
    QString episode;
    bool series{false};
};

// Turns a video filename like
//   Inception.2010.1080p.BluRay.x264-GROUP.mkv
//   Breaking.Bad.S01E02.Cat's.in.the.Bag.720p.mkv
// into a search title and, when present, the release year / episode code.
ParsedName parseVideoName(const QString &baseName)
{
    ParsedName result;
    QString name = baseName;
    name.replace(u'.', u' ');
    name.replace(u'_', u' ');

    static const QRegularExpression qualityRegex(
        uR"(\b(?:2160p|1440p|1080[pi]|720p|576p|480p|360p|4k|uhd|web[-. ]?dl|webrip|web[-. ]?rip|bluray|blu[-. ]ray|brrip|bdrip|bdremux|remux|hdrip|dvdrip|dvdscr|hdtv|camrip|hdcam|hdts|x264|x265|h\.?264|h\.?265|hevc|avc|av1|xvid|divx|10 ?bit|8 ?bit|hdr10\+?|hdr|dolby ?vision|dolby ?atmos|dts[-. ]?hd|dts|truehd|atmos|aac\d?|e?ac3|ddp?\d?(?:\.\d)?|flac|mp3|proper|repack|extended|unrated|remastered|directors? ?cut|imax|multi|dual ?audio)\b)"_s,
        QRegularExpression::CaseInsensitiveOption);

    static const QRegularExpression episodeRegex(uR"(\b[Ss](\d{1,2})[\s._-]*[Ee](\d{1,3})\b)"_s);
    const QRegularExpressionMatch episode = episodeRegex.match(name);
    if (episode.hasMatch()) {
        QString seriesTitle = cleanTitle(name.left(episode.capturedStart()));
        const QRegularExpressionMatch seriesQuality = qualityRegex.match(seriesTitle);
        if (seriesQuality.hasMatch()) {
            seriesTitle = cleanTitle(seriesTitle.left(seriesQuality.capturedStart()));
        }
        if (!seriesTitle.isEmpty()) {
            result.series = true;
            result.episode = u"S%1E%2"_s.arg(episode.captured(1).rightJustified(2, u'0'), episode.captured(2).rightJustified(2, u'0'));
            // "Breaking Bad 2008 S01E02": keep the year out of the search title.
            static const QRegularExpression seriesYear(uR"(^(.*?)[\s\(\[\-]+((?:19|20)\d{2})[\s\)\]]*$)"_s);
            const QRegularExpressionMatch yearMatch = seriesYear.match(seriesTitle);
            if (yearMatch.hasMatch() && !cleanTitle(yearMatch.captured(1)).isEmpty()) {
                seriesTitle = cleanTitle(yearMatch.captured(1));
                result.year = yearMatch.captured(2);
            }
            result.title = seriesTitle;
            return result;
        }
    }

    const QRegularExpressionMatch quality = qualityRegex.match(name);
    if (quality.hasMatch()) {
        name = name.left(quality.capturedStart());
    }

    // Release year: the last plausible 4 digit year that has text in front of
    // it. Numbers in the future ("Blade Runner 2049") stay part of the title,
    // and "1917 (2019)" becomes title "1917", year "2019".
    static const QRegularExpression yearRegex(uR"((?<!\d)((?:19|20)\d{2})(?!\d))"_s);
    const int maxYear = QDate::currentDate().year() + 1;
    QString titlePart = name;
    QString year;
    QList<QRegularExpressionMatch> yearMatches;
    QRegularExpressionMatchIterator iterator = yearRegex.globalMatch(name);
    while (iterator.hasNext()) {
        yearMatches.append(iterator.next());
    }
    for (int i = int(yearMatches.size()) - 1; i >= 0; --i) {
        const int value = yearMatches.at(i).captured(1).toInt();
        const QString prefix = cleanTitle(name.left(yearMatches.at(i).capturedStart()));
        if (value >= 1900 && value <= maxYear && !prefix.isEmpty()) {
            titlePart = name.left(yearMatches.at(i).capturedStart());
            year = yearMatches.at(i).captured(1);
            break;
        }
    }

    result.title = cleanTitle(titlePart);
    result.year = year;
    return result;
}

// Turns an audio filename like "07 - Artist - Title (Official Audio).mp3"
// into artist and title. Local tags take priority over this.
ParsedName parseAudioName(const QString &baseName)
{
    ParsedName result;
    QString name = baseName;
    name.replace(u'_', u' ');

    static const QRegularExpression trackNumber(uR"(^\s*\d{1,2}\s*[-.)]\s+)"_s);
    name.remove(trackNumber);

    static const QRegularExpression noiseBrackets(
        uR"(\s*[\(\[\{][^\)\]\}]*(?:official|lyrics?|audio|video|visualizer|hd|hq|mv|m/v|music video)[^\)\]\}]*[\)\]\}])"_s,
        QRegularExpression::CaseInsensitiveOption);
    name.remove(noiseBrackets);

    static const QRegularExpression dash(uR"(\s+[-–—]\s+)"_s);
    const QRegularExpressionMatch match = dash.match(name);
    if (match.hasMatch()) {
        const QString left = cleanTitle(name.left(match.capturedStart()));
        const QString right = cleanTitle(name.mid(match.capturedEnd()));
        if (!left.isEmpty() && !right.isEmpty()) {
            result.artist = left;
            result.title = right;
            return result;
        }
    }

    result.title = cleanTitle(name);
    return result;
}

bool isHttpOk(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    return reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
}
} // namespace

MetadataLookup::MetadataLookup(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

MetadataLookup::~MetadataLookup()
{
    cancel();
}

void MetadataLookup::cancel()
{
    ++m_serial;
    abortReply();
    m_cacheKey.clear();
}

QNetworkReply *MetadataLookup::get(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"RunaPlayer/1.0 (+https://github.com/Sectorfive03/Runa)"_s);
    request.setRawHeader("Accept", "application/json");
    request.setTransferTimeout(RequestTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    return reply;
}

void MetadataLookup::abortReply()
{
    if (!m_reply) {
        return;
    }
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

void MetadataLookup::lookup(const QUrl &url,
                            bool videoHint,
                            const QString &title,
                            const QString &artist,
                            const QString &album,
                            double durationSeconds)
{
    ++m_serial;
    abortReply();
    const quint64 serial = m_serial;
    m_cacheKey.clear();
    m_titleHint = title.trimmed();
    m_artistHint = artist.trimmed();
    m_albumHint = album.trimmed();
    m_durationSeconds = durationSeconds;

    if (!url.isLocalFile()) {
        return;
    }
    const QFileInfo info(url.toLocalFile());
    if (!info.exists() || !info.isFile()) {
        return;
    }

    const QMimeDatabase mimeDatabase;
    const QMimeType mime = mimeDatabase.mimeTypeForFile(info, QMimeDatabase::MatchExtension);
    const bool videoMime = mime.name().startsWith(u"video/"_s);
    const bool audioMime = mime.name().startsWith(u"audio/"_s) || mime.inherits(u"audio/"_s) || mime.name() == u"application/ogg"_s;
    const QString baseName = info.completeBaseName();

    // The MIME type is the most reliable signal: a stale video frame size from
    // the previously played file must not make a song look like a video.
    const bool treatAsVideo = videoMime || (!audioMime && videoHint);
    if (treatAsVideo) {
        const ParsedName parsed = parseVideoName(baseName);
        QString queryTitle = parsed.title;
        // Tag titles are usually cleaner than the filename, except for episodes
        // (where the tag is the episode name, not the series) and titles that
        // are simply a copy of the filename.
        if (!parsed.series && !m_titleHint.isEmpty() && normalizedTitle(m_titleHint) != normalizedTitle(baseName)) {
            queryTitle = m_titleHint;
        }
        if (queryTitle.isEmpty()) {
            return;
        }

        m_cacheKey = u"video:"_s + normalizedTitle(queryTitle) + u'|' + parsed.year;
        const auto cached = m_cache.constFind(m_cacheKey);
        if (cached != m_cache.constEnd()) {
            const OnlineMetadata metadata = cached.value();
            QMetaObject::invokeMethod(this, [this, serial, metadata]() {
                if (serial == m_serial) {
                    Q_EMIT finished(metadata);
                }
            }, Qt::QueuedConnection);
            return;
        }
        startVideoLookup(queryTitle, parsed.year, parsed.series);
        return;
    }

    const ParsedName parsed = parseAudioName(baseName);
    const QString searchTitle = m_titleHint.isEmpty() ? parsed.title : m_titleHint;
    const QString searchArtist = m_artistHint.isEmpty() ? parsed.artist : m_artistHint;
    if (searchTitle.isEmpty()) {
        return;
    }

    m_cacheKey = u"music:"_s + normalizedTitle(searchTitle) + u'|' + normalizedTitle(searchArtist) + u'|' + normalizedTitle(m_albumHint);
    const auto cached = m_cache.constFind(m_cacheKey);
    if (cached != m_cache.constEnd()) {
        const OnlineMetadata metadata = cached.value();
        QMetaObject::invokeMethod(this, [this, serial, metadata]() {
            if (serial == m_serial) {
                Q_EMIT finished(metadata);
            }
        }, Qt::QueuedConnection);
        return;
    }
    startMusicLookup(searchTitle, searchArtist, false);
}

void MetadataLookup::emitResult(const OnlineMetadata &metadata, quint64 serial)
{
    if (serial != m_serial || !metadata.isValid()) {
        return;
    }
    if (!m_cacheKey.isEmpty()) {
        if (m_cache.size() >= 128) {
            m_cache.clear();
        }
        m_cache.insert(m_cacheKey, metadata);
    }
    Q_EMIT finished(metadata);
}

// ---------------------------------------------------------------------------
// Movies and series
// ---------------------------------------------------------------------------

void MetadataLookup::startVideoLookup(const QString &queryTitle, const QString &yearHint, bool seriesHint)
{
    Q_UNUSED(seriesHint)
    const quint64 serial = m_serial;
    QString first = u"x"_s;
    if (!queryTitle.isEmpty() && queryTitle.at(0).unicode() < 128 && queryTitle.at(0).isLetterOrNumber()) {
        first = queryTitle.at(0).toLower();
    }
    QUrl url;
    url.setScheme(u"https"_s);
    url.setHost(u"v3.sg.media-imdb.com"_s);
    url.setPath(u"/suggestion/%1/%2.json"_s.arg(first, queryTitle));
    QNetworkReply *reply = get(url);
    connect(reply, &QNetworkReply::finished, this, [this, reply, serial, queryTitle, yearHint]() {
        handleVideoSuggestion(reply, serial, queryTitle, yearHint);
    });
}

void MetadataLookup::handleVideoSuggestion(QNetworkReply *reply, quint64 serial, const QString &queryTitle, const QString &yearHint)
{
    reply->deleteLater();
    if (m_reply == reply) {
        m_reply = nullptr;
    }
    if (serial != m_serial) {
        return;
    }
    if (!isHttpOk(reply)) {
        qCDebug(RunaplayerGeneral) << "IMDb suggestion lookup failed" << reply->errorString();
        return;
    }

    const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
    const QJsonArray items = root.value(u"d"_s).toArray();

    Suggestion best;
    double bestScore = 0.0;
    double bestTitleScore = 0.0;
    for (const QJsonValue &value : items) {
        const QJsonObject item = value.toObject();
        const QString id = item.value(u"id"_s).toString();
        if (!id.startsWith(u"tt"_s)) {
            continue;
        }
        const QString qid = item.value(u"qid"_s).toString();
        if (qid == u"videoGame"_s || qid == u"podcastSeries"_s || qid == u"podcastEpisode"_s
            || qid == u"musicVideo"_s || qid == u"audiobook"_s) {
            continue;
        }

        const QString label = item.value(u"l"_s).toString();
        const double titleSimilarity = titleScore(queryTitle, label);
        if (titleSimilarity < MinVideoTitleScore) {
            continue;
        }

        QString candidateYear;
        if (item.value(u"y"_s).toInt() > 0) {
            candidateYear = QString::number(item.value(u"y"_s).toInt());
        } else {
            static const QRegularExpression yearRegex(uR"(\b(?:19|20)\d{2}\b)"_s);
            candidateYear = yearRegex.match(item.value(u"tl"_s).toString()).captured(0);
        }

        double score = titleSimilarity;
        if (!yearHint.isEmpty()) {
            if (candidateYear == yearHint) {
                score += 0.35;
            } else if (!candidateYear.isEmpty()) {
                score -= 0.12;
            }
        }
        if (qid == u"movie"_s || qid == u"tvMovie"_s || qid == u"tvSeries"_s || qid == u"tvMiniSeries"_s || qid == u"tvSpecial"_s) {
            score += 0.06;
        } else if (qid == u"short"_s || qid == u"video"_s || qid == u"tvShort"_s) {
            score -= 0.06;
        } else if (qid == u"tvEpisode"_s) {
            score -= 0.10;
        }

        if (score > bestScore) {
            bestScore = score;
            bestTitleScore = titleSimilarity;
            best.id = id;
            best.title = label;
            best.typeLabel = item.value(u"tl"_s).toString();
            best.qid = qid;
            best.year = candidateYear;
            best.imageUrl = item.value(u"i"_s).toObject().value(u"imageUrl"_s).toString();
        }
    }

    if (best.id.isEmpty() || bestTitleScore < MinVideoTitleScore || bestScore < MinVideoTitleScore) {
        qCDebug(RunaplayerGeneral) << "No IMDb match for" << queryTitle << yearHint;
        return;
    }

    startCinemeta(best, yearHint, serial);
}

void MetadataLookup::startCinemeta(const Suggestion &suggestion, const QString &yearHint, quint64 serial)
{
    QUrl url;
    url.setScheme(u"https"_s);
    url.setHost(u"v3-cinemeta.strem.io"_s);
    url.setPath(u"/meta/%1/%2.json"_s.arg(isSeriesQid(suggestion.qid) ? u"series"_s : u"movie"_s, suggestion.id));
    QNetworkReply *reply = get(url);
    connect(reply, &QNetworkReply::finished, this, [this, reply, serial, suggestion, yearHint]() {
        handleCinemeta(reply, serial, suggestion, yearHint);
    });
}

void MetadataLookup::handleCinemeta(QNetworkReply *reply, quint64 serial, const Suggestion &suggestion, const QString &yearHint)
{
    reply->deleteLater();
    if (m_reply == reply) {
        m_reply = nullptr;
    }
    if (serial != m_serial) {
        return;
    }

    // Cinemeta adds the IMDb rating, genres, runtime and a reliable poster.
    // IMDb's suggestion data is already enough for a useful status if this
    // second request fails.
    QJsonObject meta;
    if (isHttpOk(reply)) {
        meta = QJsonDocument::fromJson(reply->readAll()).object().value(u"meta"_s).toObject();
    }
    if (meta.isEmpty()) {
        finishVideoBasic(suggestion, yearHint, serial);
        return;
    }

    OnlineMetadata result;
    const bool series = isSeriesQid(suggestion.qid) || meta.value(u"type"_s).toString() == u"series"_s;
    result.kind = series ? OnlineMetadata::Kind::Series : OnlineMetadata::Kind::Movie;
    result.title = meta.value(u"name"_s).toString(suggestion.title);
    result.year = meta.value(u"releaseInfo"_s).toString(suggestion.year);
    result.imdbId = suggestion.id;
    result.imdbRating = meta.value(u"imdbRating"_s).toString();
    result.runtime = meta.value(u"runtime"_s).toString();
    for (const QJsonValue &genre : meta.value(u"genres"_s).toArray()) {
        const QString name = genre.toString();
        if (!name.isEmpty()) {
            result.genres.append(name);
        }
    }
    result.imageUrl = meta.value(u"poster"_s).toString();
    if (!result.imageUrl.startsWith(u"http"_s)) {
        result.imageUrl = suggestion.imageUrl;
    }
    result.pageUrl = u"https://www.imdb.com/title/%1/"_s.arg(suggestion.id);
    result.source = u"IMDb"_s;
    emitResult(result, serial);
}

void MetadataLookup::finishVideoBasic(const Suggestion &suggestion, const QString &yearHint, quint64 serial)
{
    Q_UNUSED(yearHint)
    OnlineMetadata result;
    result.kind = isSeriesQid(suggestion.qid) ? OnlineMetadata::Kind::Series : OnlineMetadata::Kind::Movie;
    result.title = suggestion.title;
    result.year = suggestion.year;
    result.imdbId = suggestion.id;
    result.imageUrl = suggestion.imageUrl;
    result.pageUrl = u"https://www.imdb.com/title/%1/"_s.arg(suggestion.id);
    result.source = u"IMDb"_s;
    emitResult(result, serial);
}

// ---------------------------------------------------------------------------
// Music
// ---------------------------------------------------------------------------

void MetadataLookup::startMusicLookup(const QString &title, const QString &artist, bool fallback)
{
    const quint64 serial = m_serial;
    const auto quote = [](QString text) {
        text.remove(u'"');
        return text.trimmed();
    };
    QString expression;
    if (!fallback) {
        if (!artist.isEmpty()) {
            expression = u"track:\"%1\" artist:\"%2\""_s.arg(quote(title), quote(artist));
        } else {
            expression = u"track:\"%1\""_s.arg(quote(title));
        }
    } else {
        expression = artist.isEmpty() ? title : u"%1 %2"_s.arg(title, artist);
    }

    QUrl url(u"https://api.deezer.com/search"_s);
    QUrlQuery query;
    query.addQueryItem(u"q"_s, expression);
    query.addQueryItem(u"limit"_s, u"10"_s);
    url.setQuery(query);
    QNetworkReply *reply = get(url);
    connect(reply, &QNetworkReply::finished, this, [this, reply, serial, title, artist, fallback]() {
        handleMusic(reply, serial, title, artist, fallback);
    });
}

void MetadataLookup::handleMusic(QNetworkReply *reply, quint64 serial, const QString &searchTitle, const QString &searchArtist, bool fallback)
{
    reply->deleteLater();
    if (m_reply == reply) {
        m_reply = nullptr;
    }
    if (serial != m_serial) {
        return;
    }
    if (!isHttpOk(reply)) {
        qCDebug(RunaplayerGeneral) << "Deezer lookup failed" << reply->errorString();
        return;
    }

    const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
    const QJsonArray data = root.value(u"data"_s).toArray();
    if (data.isEmpty()) {
        if (!fallback && !searchArtist.isEmpty()) {
            startMusicLookup(searchTitle, searchArtist, true);
        }
        return;
    }

    QJsonObject bestTrack;
    double bestScore = 0.0;
    double bestTitleScore = 0.0;
    for (const QJsonValue &value : data) {
        const QJsonObject track = value.toObject();
        const QString trackTitle = track.value(u"title"_s).toString();
        const QString artistName = track.value(u"artist"_s).toObject().value(u"name"_s).toString();
        const QString albumTitle = track.value(u"album"_s).toObject().value(u"title"_s).toString();

        const double titleSimilarity = titleScore(searchTitle, trackTitle);
        if (titleSimilarity < MinMusicTitleScore) {
            continue;
        }

        double score = titleSimilarity;
        if (!searchArtist.isEmpty()) {
            const double artistSimilarity = titleScore(searchArtist, artistName);
            score += 0.25 * artistSimilarity;
            if (artistSimilarity < 0.5) {
                score -= 0.15;
            }
        }
        if (!m_albumHint.isEmpty()) {
            score += 0.10 * titleScore(m_albumHint, albumTitle);
        }
        const int trackDuration = track.value(u"duration"_s).toInt();
        if (m_durationSeconds > 5.0 && trackDuration > 0 && std::abs(double(trackDuration) - m_durationSeconds) <= 4.0) {
            score += 0.15;
        }

        if (score > bestScore) {
            bestScore = score;
            bestTitleScore = titleSimilarity;
            bestTrack = track;
        }
    }

    if (bestTrack.isEmpty() || bestTitleScore < MinMusicTitleScore) {
        if (!fallback && !searchArtist.isEmpty()) {
            startMusicLookup(searchTitle, searchArtist, true);
        }
        return;
    }

    const QJsonObject album = bestTrack.value(u"album"_s).toObject();
    OnlineMetadata result;
    result.kind = OnlineMetadata::Kind::Music;
    result.title = bestTrack.value(u"title"_s).toString();
    result.artist = bestTrack.value(u"artist"_s).toObject().value(u"name"_s).toString();
    result.album = album.value(u"title"_s).toString();
    result.imageUrl = album.value(u"cover_big"_s).toString();
    if (result.imageUrl.isEmpty()) {
        result.imageUrl = album.value(u"cover_xl"_s).toString();
    }
    if (result.imageUrl.isEmpty()) {
        result.imageUrl = album.value(u"cover_medium"_s).toString();
    }
    const qint64 trackId = bestTrack.value(u"id"_s).toVariant().toLongLong();
    if (trackId > 0) {
        result.pageUrl = u"https://www.deezer.com/track/%1"_s.arg(trackId);
    }
    result.source = u"Deezer"_s;
    emitResult(result, serial);
}

#include "moc_metadatalookup.cpp"
