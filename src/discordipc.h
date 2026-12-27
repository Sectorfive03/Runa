/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DISCORDIPC_H
#define DISCORDIPC_H

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

class QLocalSocket;
class QTimer;

// Minimal Discord Rich Presence IPC client.
//
// Talks to the local Discord client directly (named pipes on Windows, unix
// sockets elsewhere) using the documented RPC framing, so Runa does not need
// the Discord SDK or any extra dependency.
class DiscordIpc : public QObject
{
    Q_OBJECT

public:
    explicit DiscordIpc(QObject *parent = nullptr);
    ~DiscordIpc() override;

    // Starts connecting to the first available Discord IPC endpoint and
    // performs the handshake with the given application id.
    void connectToDiscord(const QString &clientId);
    void disconnectFromDiscord();

    bool isReady() const;
    QString clientId() const;

    void setActivity(const QJsonObject &activity);
    void clearActivity();

Q_SIGNALS:
    // Handshake finished, activities can be sent.
    void ready();
    // No running Discord client was found on any IPC endpoint.
    void unavailable();
    // Discord closed the connection or reported an error (invalid id, ...).
    void failed(const QString &reason);

private:
    void tryNextEndpoint();
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onHandshakeTimeout();
    void writeFrame(quint32 opcode, const QByteArray &payload);
    void handleFrame(quint32 opcode, const QByteArray &payload);
    void abortConnection();
    void sendCommand(const QJsonObject &command);

    QLocalSocket *m_socket{nullptr};
    QTimer *m_handshakeTimer{nullptr};
    QByteArray m_buffer;
    QString m_clientId;
    int m_endpointIndex{-1};
    bool m_connecting{false};
    bool m_connected{false};
    bool m_ready{false};
    bool m_aborting{false};
};

#endif // DISCORDIPC_H
