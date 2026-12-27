/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DISCORDPRESENCE_H
#define DISCORDPRESENCE_H

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <qqmlregistration.h>

#include "metadatalookup.h"

class DiscordIpc;
class VlcItem;

// Publishes what Runa is playing as Discord Rich Presence.
//
// The QML singleton is created once and wired to the player in Main.qml.
// Settings live in DiscordSettings (Settings > Discord).
class DiscordPresence : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(VlcItem *player READ player WRITE setPlayer NOTIFY playerChanged)
    Q_PROPERTY(bool connected READ isConnected NOTIFY statusChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // What the Discord activity currently looks like (details, state, images,
    // link, source), used for the live preview in Settings > Discord.
    Q_PROPERTY(QVariantMap activityPreview READ activityPreview NOTIFY previewChanged)

public:
    explicit DiscordPresence(QObject *parent = nullptr);
    ~DiscordPresence() override;

    VlcItem *player() const;
    void setPlayer(VlcItem *player);

    bool isConnected() const;
    QString status() const;
    QVariantMap activityPreview() const;

Q_SIGNALS:
    void playerChanged();
    void statusChanged();
    void previewChanged();

private:
    void applySettings();
    void connectClient();
    void stopConnection();
    void setStatus(const QString &status, bool connected);
    void fetchMetadata(const QUrl &url);
    void startOnlineLookup();
    void updatePreview(const QJsonObject &activity);
    void scheduleUpdate(int delayMs);
    void sendActivity();
    QJsonObject buildActivity() const;
    QString largeImage() const;
    QString metadataLinkLabel() const;

    DiscordIpc *m_ipc{nullptr};
    MetadataLookup *m_lookup{nullptr};
    QPointer<VlcItem> m_player;

    QTimer m_updateTimer;
    QTimer m_seekTimer;
    QTimer m_reconnectTimer;

    QString m_status;
    bool m_connected{false};
    bool m_connecting{false};
    bool m_hasError{false};
    QString m_activeClientId;

    // Tag metadata of the current file, read asynchronously.
    QString m_title;
    QString m_artist;
    QString m_album;
    int m_metadataRequest{0};
    bool m_metadataFinished{false};

    // Extra information found online for the current file (IMDb / Deezer).
    OnlineMetadata m_online;
    QString m_onlineUrl;
    bool m_onlineRequested{false};

    // Live preview of the activity for the settings page.
    QVariantMap m_preview;

    // State of the activity last sent to Discord.
    bool m_activityVisible{false};
    bool m_sentPlaying{false};
    double m_sentPosition{0.0};
    double m_sentRate{1.0};
    qint64 m_sentAtMs{0};
    QJsonObject m_lastActivity;
    bool m_lastActivityValid{false};

    // Timestamps of the last SET_ACTIVITY commands for Discord's rate limit
    // (5 requests per 20 seconds).
    QList<qint64> m_sendTimes;
};

#endif // DISCORDPRESENCE_H
