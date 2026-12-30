// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104server.h>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#ifdef QIEC104_HAS_TLS
#include <QtNetwork/QSslServer>
#include <QtNetwork/QSslKey>
#endif

QIec104ServerSession::QIec104ServerSession(QTcpSocket *socket,
                                           const QIec104ConnectionParameters &parameters,
                                           QObject *parent)
    : QIec104Connection(parent)
{
    attach(socket, parameters, false);
}

QIec104Server::QIec104Server(QObject *parent)
    : QObject(parent), _listener(nullptr)
{
}

static QHostAddress normalized(const QHostAddress &address)
{
    bool ipv4 = false;
    const auto value = address.toIPv4Address(&ipv4);
    return ipv4 ? QHostAddress(value) : address;
}

QIec104RedundancyGroup *QIec104Server::addRedundancyGroup(const QString &name,
                                                         const QList<QHostAddress> &peers,
                                                         int capacity)
{
    if (isListening() || !_sessions.isEmpty() || name.trimmed().isEmpty() || capacity <= 0
        || (peers.isEmpty() && _fallback))
        return nullptr;
    for (auto *group : findChildren<QIec104RedundancyGroup *>(Qt::FindDirectChildrenOnly)) {
        if (group->name() == name)
            return nullptr;
    }
    for (const auto &peer : peers) {
        if (peer.isNull() || _groups.contains(normalized(peer)))
            return nullptr;
    }
    auto *group = new QIec104RedundancyGroup(name, capacity, this);
    if (peers.isEmpty())
        _fallback = group;
    for (const auto &peer : peers)
        _groups.insert(normalized(peer), group);
    return group;
}

void QIec104Server::listen(const QHostAddress &address, quint16 port,
                           const QIec104ConnectionParameters &parameters)
{
    if (isListening() || !parameters.isValid()) {
        emit errorOccurred(QStringLiteral("Invalid IEC 104 parameters or server already listening"));
        return;
    }
#ifdef QIEC104_HAS_TLS
    if (parameters.tls) {
        auto config = *parameters.tls;
        if (!QSslSocket::supportsSsl() || config.localCertificate().isNull() || config.privateKey().isNull()) {
            emit errorOccurred(QStringLiteral("TLS requires a backend, server certificate and private key"));
            return;
        }
        if (config.protocol() != QSsl::TlsV1_2 && config.protocol() != QSsl::TlsV1_3
            && config.protocol() != QSsl::TlsV1_3OrLater)
            config.setProtocol(QSsl::TlsV1_2OrLater);
        auto *secure = new QSslServer(this);
        secure->setHandshakeTimeout(int(parameters.t0.count() * 1000));
        secure->setSslConfiguration(config);
        connect(secure, &QSslServer::errorOccurred, this, [this](QSslSocket *socket, QAbstractSocket::SocketError) {
            emit errorOccurred(socket->errorString());
        });
        // newConnection may precede the end of the handshake.
        connect(secure, &QTcpServer::pendingConnectionAvailable, this, &QIec104Server::acceptPending);
        _listener = secure;
    } else
#endif
    {
        _listener = new QTcpServer(this);
        connect(_listener, &QTcpServer::newConnection, this, &QIec104Server::acceptPending);
    }
    connect(_listener, &QTcpServer::acceptError, this, [this] {
        emit errorOccurred(_listener->errorString());
    });
    _parameters = parameters;
    if (!_listener->listen(address, port)) {
        const auto error = _listener->errorString();
        _listener->deleteLater();
        _listener = nullptr;
        emit errorOccurred(error);
    }
}

bool QIec104Server::isListening() const
{
    return _listener && _listener->isListening();
}

quint16 QIec104Server::serverPort() const
{
    return _listener ? _listener->serverPort() : 0;
}

void QIec104Server::acceptPending()
{
    while (isListening() && _listener->hasPendingConnections()) {
        auto *socket = _listener->nextPendingConnection();
        if (!socket)
            return;
        auto *group = _groups.value(normalized(socket->peerAddress()), _fallback);
        if (!group && !_groups.isEmpty()) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        auto *session = new QIec104ServerSession(socket, _parameters, this);
        _sessions.insert(session);
        connect(session, &QIecEndpoint::closed, this, [this, session] {
            _sessions.remove(session);
            session->deleteLater();
        });
        connect(session, &QObject::destroyed, this, [this, session] { _sessions.remove(session); });
        if (group)
            group->attach(session);
        emit sessionOpened(session);
    }
}

void QIec104Server::close()
{
    if (_listener) {
        _listener->disconnect(this);
        _listener->close();
        _listener->deleteLater();
        _listener = nullptr;
    }
    const auto sessions = _sessions;
    for (auto *session : sessions) {
        if (_sessions.contains(session))
            session->close();
    }
}
