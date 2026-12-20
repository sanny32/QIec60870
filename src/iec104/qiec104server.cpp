// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104server.h>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

QIec104ServerSession::QIec104ServerSession(QTcpSocket *socket,
                                           const QIec104ConnectionParameters &parameters,
                                           QObject *parent)
    : QIec104Connection(parent)
{
    attach(socket, parameters, false);
}

QIec104Server::QIec104Server(QObject *parent)
    : QObject(parent), _listener(new QTcpServer(this))
{
    connect(_listener, &QTcpServer::newConnection, this, &QIec104Server::acceptPending);
    connect(_listener, &QTcpServer::acceptError, this, [this] {
        emit errorOccurred(_listener->errorString());
    });
}

void QIec104Server::listen(const QHostAddress &address, quint16 port,
                           const QIec104ConnectionParameters &parameters)
{
    if (isListening() || !parameters.isValid()) {
        emit errorOccurred(QStringLiteral("Invalid IEC 104 parameters or server already listening"));
        return;
    }
    _parameters = parameters;
    if (!_listener->listen(address, port))
        emit errorOccurred(_listener->errorString());
}

bool QIec104Server::isListening() const
{
    return _listener->isListening();
}

quint16 QIec104Server::serverPort() const
{
    return _listener->serverPort();
}

void QIec104Server::acceptPending()
{
    while (isListening() && _listener->hasPendingConnections()) {
        auto *socket = _listener->nextPendingConnection();
        if (!socket)
            return;
        auto *session = new QIec104ServerSession(socket, _parameters, this);
        _sessions.insert(session);
        connect(session, &QIecEndpoint::closed, this, [this, session] {
            _sessions.remove(session);
            session->deleteLater();
        });
        connect(session, &QObject::destroyed, this, [this, session] { _sessions.remove(session); });
        emit sessionOpened(session);
    }
}

void QIec104Server::close()
{
    _listener->close();
    const auto sessions = _sessions;
    for (auto *session : sessions) {
        if (_sessions.contains(session))
            session->close();
    }
}
