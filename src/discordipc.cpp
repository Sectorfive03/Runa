/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "discordipc.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTimer>
#include <QUuid>
#include <QtEndian>

#include "logging/_general.h"

using namespace Qt::StringLiterals;

namespace
{
// Discord IPC opcodes.
constexpr quint32 OpHandshake = 0;
constexpr quint32 OpFrame = 1;
constexpr quint32 OpClose = 2;
constexpr quint32 OpPing = 3;
constexpr quint32 OpPong = 4;

// Upper bound for a single incoming frame. Activity payloads are tiny; this
// only guards the parser against a corrupt length field.
constexpr quint32 MaxFrameSize = 1024 * 1024;

// Discord exposes 10 IPC endpoints, discord-ipc-0 .. discord-ipc-9. Usually
// the running client listens on the first one, but other installed clients
// (Canary, PTB, Vesktop, ...) can occupy lower slots.
QStringList endpoints()
{
    QStringList result;
#ifdef Q_OS_WIN
    for (int i = 0; i < 10; ++i) {
        result.append(u"\\\\.\\pipe\\discord-ipc-%1"_s.arg(i));
    }
#else
    QStringList dirs;
    const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtimeDir.isEmpty()) {
        dirs.append(runtimeDir);
        // Sandboxed Discord builds keep their socket in an app subdirectory.
        dirs.append(runtimeDir + u"/app/com.discordapp.Discord"_s);
        dirs.append(runtimeDir + u"/app/com.discordapp.DiscordCanary"_s);
        dirs.append(runtimeDir + u"/snap.discord"_s);
    }
    for (const char *variable : {"TMPDIR", "TMP", "TEMP"}) {
        const QString dir = qEnvironmentVariable(variable);
        if (!dir.isEmpty()) {
            dirs.append(dir);
        }
    }
    dirs.append(u"/tmp"_s);
    dirs.removeDuplicates();
    for (const QString &dir : dirs) {
        for (int i = 0; i < 10; ++i) {
            result.append(dir + u"/discord-ipc-%1"_s.arg(i));
        }
    }
#endif
    return result;
}
} // namespace

DiscordIpc::DiscordIpc(QObject *parent)
    : QObject(parent)
    , m_socket(new QLocalSocket(this))
    , m_handshakeTimer(new QTimer(this))
{
    m_handshakeTimer->setSingleShot(true);
    m_handshakeTimer->setInterval(10000);

    connect(m_socket, &QLocalSocket::connected, this, &DiscordIpc::onConnected);
    connect(m_socket, &QLocalSocket::readyRead, this, &DiscordIpc::onReadyRead);
    connect(m_socket, &QLocalSocket::disconnected, this, &DiscordIpc::onDisconnected);
    connect(m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError error) {
        if (m_aborting) {
            return;
        }
        if (m_ready) {
            qCDebug(RunaplayerGeneral) << "Discord IPC socket error" << error << m_socket->errorString();
            m_ready = false;
            m_connecting = false;
            abortConnection();
            Q_EMIT failed(tr("Lost connection to Discord"));
            return;
        }
        if (m_connected) {
            // The pipe was open, so Discord is running but the connection
            // went away during the handshake (e.g. invalid application id).
            const QString errorString = m_socket->errorString();
            m_connecting = false;
            abortConnection();
            Q_EMIT failed(errorString.isEmpty() ? tr("Discord rejected the connection. Check the Application ID.") : errorString);
            return;
        }
        // Connecting to one endpoint failed (no Discord there); try the next.
        // Queued so a synchronous error from connectToServer() never recurses.
        m_handshakeTimer->stop();
        QMetaObject::invokeMethod(this, &DiscordIpc::tryNextEndpoint, Qt::QueuedConnection);
    });
    connect(m_handshakeTimer, &QTimer::timeout, this, &DiscordIpc::onHandshakeTimeout);
}

DiscordIpc::~DiscordIpc()
{
    disconnectFromDiscord();
}

void DiscordIpc::connectToDiscord(const QString &clientId)
{
    abortConnection();
    m_clientId = clientId.trimmed();
    m_buffer.clear();
    m_endpointIndex = -1;
    m_ready = false;
    m_connecting = true;
    QMetaObject::invokeMethod(this, &DiscordIpc::tryNextEndpoint, Qt::QueuedConnection);
}

void DiscordIpc::disconnectFromDiscord()
{
    const bool wasConnected = m_ready;
    m_ready = false;
    m_connecting = false;
    m_handshakeTimer->stop();
    abortConnection();
    Q_UNUSED(wasConnected)
}

bool DiscordIpc::isReady() const
{
    return m_ready;
}

QString DiscordIpc::clientId() const
{
    return m_clientId;
}

void DiscordIpc::tryNextEndpoint()
{
    // A connection attempt is already running (or the second of two queued
    // retries fired); nothing to do.
    if (!m_connecting || m_socket->state() != QLocalSocket::UnconnectedState) {
        return;
    }

    const QStringList candidates = endpoints();
    ++m_endpointIndex;

    // pick the next endpoint that could actually be dialed
    while (m_endpointIndex < candidates.size()) {
        m_buffer.clear();
        m_handshakeTimer->start();
        m_socket->connectToServer(candidates.at(m_endpointIndex));
        if (m_socket->state() != QLocalSocket::UnconnectedState) {
            return;
        }
        // Failed synchronously (for example the pipe does not exist). The
        // errorOccurred handler may also schedule us; the state check at the
        // top makes a duplicate call harmless.
        ++m_endpointIndex;
    }

    // Every endpoint failed: Discord is not running.
    m_connecting = false;
    m_handshakeTimer->stop();
    m_endpointIndex = -1;
    Q_EMIT unavailable();
}

void DiscordIpc::onConnected()
{
    if (!m_connecting) {
        abortConnection();
        return;
    }
    m_connected = true;
    m_handshakeTimer->start();

    const QJsonObject handshake{
        {u"v"_s, 1},
        {u"client_id"_s, m_clientId},
    };
    writeFrame(OpHandshake, QJsonDocument(handshake).toJson(QJsonDocument::Compact));
}

void DiscordIpc::onReadyRead()
{
    m_buffer.append(m_socket->readAll());

    while (m_buffer.size() >= 8) {
        const auto *data = reinterpret_cast<const uchar *>(m_buffer.constData());
        const quint32 opcode = qFromLittleEndian<quint32>(data);
        const quint32 length = qFromLittleEndian<quint32>(data + 4);
        if (length > MaxFrameSize) {
            qCWarning(RunaplayerGeneral) << "Discord IPC frame too large" << length;
            m_connecting = false;
            abortConnection();
            Q_EMIT failed(tr("Invalid data from Discord"));
            return;
        }
        if (m_buffer.size() < 8 + int(length)) {
            break;
        }

        const QByteArray payload = m_buffer.mid(8, int(length));
        m_buffer.remove(0, 8 + int(length));
        handleFrame(opcode, payload);
        if (!m_connecting && !m_ready) {
            return;
        }
    }
}

void DiscordIpc::handleFrame(quint32 opcode, const QByteArray &payload)
{
    switch (opcode) {
    case OpFrame: {
        const QJsonObject object = QJsonDocument::fromJson(payload).object();
        const QString command = object.value(u"cmd"_s).toString();
        const QString event = object.value(u"evt"_s).toString();

        if (!m_ready) {
            if (command == u"DISPATCH"_s && event == u"READY"_s) {
                m_ready = true;
                m_connecting = false;
                m_handshakeTimer->stop();
                Q_EMIT ready();
            } else if (event == u"ERROR"_s) {
                const QJsonObject data = object.value(u"data"_s).toObject();
                const QString message = data.value(u"message"_s).toString();
                m_connecting = false;
                abortConnection();
                Q_EMIT failed(message.isEmpty() ? tr("Discord rejected the connection") : message);
            }
            return;
        }

        if (event == u"ERROR"_s) {
            const QJsonObject data = object.value(u"data"_s).toObject();
            qCDebug(RunaplayerGeneral) << "Discord rejected a command:"
                                       << data.value(u"message"_s).toString()
                                       << data.value(u"code"_s).toInt();
        }
        return;
    }
    case OpClose: {
        const QJsonObject object = QJsonDocument::fromJson(payload).object();
        const QString message = object.value(u"message"_s).toString();
        const int code = object.value(u"code"_s).toInt();
        qCDebug(RunaplayerGeneral) << "Discord closed the IPC connection" << code << message;
        if (m_connecting) {
            m_connecting = false;
            abortConnection();
            Q_EMIT failed(message.isEmpty() ? tr("Discord rejected the connection") : message);
        } else {
            m_ready = false;
            abortConnection();
            Q_EMIT failed(message.isEmpty() ? tr("Discord closed the connection") : message);
        }
        return;
    }
    case OpPing:
        // Keep-alive: Discord expects the same payload back as a pong.
        writeFrame(OpPong, payload);
        return;
    case OpPong:
    case OpHandshake:
    default:
        return;
    }
}

void DiscordIpc::onHandshakeTimeout()
{
    if (m_ready || !m_connecting) {
        return;
    }
    m_connecting = false;
    abortConnection();
    Q_EMIT failed(tr("Discord did not respond"));
}

void DiscordIpc::onDisconnected()
{
    if (m_aborting) {
        return;
    }
    const bool wasConnected = m_connected;
    m_connected = false;
    if (m_ready) {
        m_ready = false;
        Q_EMIT failed(tr("Discord closed the connection"));
        return;
    }
    if (m_connecting && wasConnected) {
        // Discord accepted the pipe but hung up before completing the
        // handshake. That is not "not running", it is a rejected handshake
        // (for example an invalid application id).
        m_connecting = false;
        abortConnection();
        Q_EMIT failed(tr("Discord rejected the connection. Check the Application ID."));
    }
}

void DiscordIpc::writeFrame(quint32 opcode, const QByteArray &payload)
{
    if (m_socket->state() != QLocalSocket::ConnectedState) {
        return;
    }

    QByteArray frame(8, Qt::Uninitialized);
    qToLittleEndian<quint32>(opcode, reinterpret_cast<uchar *>(frame.data()));
    qToLittleEndian<quint32>(quint32(payload.size()), reinterpret_cast<uchar *>(frame.data()) + 4);
    frame.append(payload);
    m_socket->write(frame);
    m_socket->flush();
}

void DiscordIpc::sendCommand(const QJsonObject &command)
{
    if (!m_ready) {
        return;
    }
    writeFrame(OpFrame, QJsonDocument(command).toJson(QJsonDocument::Compact));
}

void DiscordIpc::setActivity(const QJsonObject &activity)
{
    if (!m_ready) {
        return;
    }
    const QJsonObject args{
        {u"pid"_s, QCoreApplication::applicationPid()},
        {u"activity"_s, activity},
    };
    sendCommand({
        {u"cmd"_s, u"SET_ACTIVITY"_s},
        {u"args"_s, args},
        {u"nonce"_s, QUuid::createUuid().toString(QUuid::WithoutBraces)},
    });
}

void DiscordIpc::clearActivity()
{
    if (!m_ready) {
        return;
    }
    const QJsonObject args{
        {u"pid"_s, QCoreApplication::applicationPid()},
        {u"activity"_s, QJsonValue::Null},
    };
    sendCommand({
        {u"cmd"_s, u"SET_ACTIVITY"_s},
        {u"args"_s, args},
        {u"nonce"_s, QUuid::createUuid().toString(QUuid::WithoutBraces)},
    });
}

void DiscordIpc::abortConnection()
{
    m_aborting = true;
    m_handshakeTimer->stop();
    m_socket->abort();
    m_aborting = false;
    m_connected = false;
    m_buffer.clear();
}

#include "moc_discordipc.cpp"
