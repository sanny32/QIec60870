// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104connection.h>
#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecasduvalidator.h>
#include <QtNetwork/QTcpSocket>
#ifdef QIEC104_HAS_TLS
#include <QtNetwork/QSslSocket>
#endif
#include "qiec104apci_p.h"

QIec104Connection::QIec104Connection(QObject *parent)
    : QIecTransportEndpoint(parent)
{
}

bool QIec104Connection::isConnected() const
{
    return !_closing && _socket && _socket->state() == QAbstractSocket::ConnectedState
        && _apci->state() != QIec104Apci::State::Connecting
        && _apci->state() != QIec104Apci::State::Failed;
}

#ifdef QIEC104_HAS_TLS
QSslCertificate QIec104Connection::peerCertificate() const
{
    const auto *socket = qobject_cast<QSslSocket *>(_socket);
    return socket && socket->isEncrypted() ? socket->peerCertificate() : QSslCertificate{};
}
#endif

bool QIec104Connection::isEncrypted() const
{
#ifdef QIEC104_HAS_TLS
    const auto *socket = qobject_cast<QSslSocket *>(_socket);
    return socket && socket->isEncrypted();
#else
    return false;
#endif
}

bool QIec104Connection::isDataTransferActive() const
{
    return isConnected() && _apci->state() == QIec104Apci::State::Active;
}

QHostAddress QIec104Connection::peerAddress() const
{
    return _socket ? _socket->peerAddress() : QHostAddress{};
}

quint16 QIec104Connection::peerPort() const
{
    return _socket ? _socket->peerPort() : 0;
}

void QIec104Connection::attach(QTcpSocket *socket, const QIec104ConnectionParameters &parameters, bool client)
{
    using Role = QIec104Apci::Role;
    _apci = new QIec104Apci(client ? Role::Client : Role::Server, parameters, this);
    _socket = socket;
    socket->setParent(_apci);
    socket->setReadBufferSize(64 * 1024);
    connect(socket, &QTcpSocket::readyRead, this, &QIec104Connection::readAvailable);
    connect(socket, &QTcpSocket::disconnected, this, &QIec104Connection::close);
    connect(socket, &QTcpSocket::errorOccurred, this, [this, socket](QAbstractSocket::SocketError error) {
        if (error != QAbstractSocket::RemoteHostClosedError)
            finish(socket->errorString());
    });
    connect(_apci, &QIec104Apci::apduReady, this, [this, socket](const QByteArray &frame) {
        if (socket->write(frame) != frame.size())
            finish(socket->errorString());
        else
            emit frameSent(frame);
    });
    connect(_apci, &QIec104Apci::frameReceived, this, &QIecTransportEndpoint::frameReceived);
    connect(_apci, &QIec104Apci::payloadReceived, this, [this](const QByteArray &payload) {
        QString error;
        const auto asdu = QIecAsduCodec{}.decode(payload, {}, &error);
        if (asdu)
            emit asduReceived(*asdu);
        else
            emit errorOccurred(error);
    });
    connect(_apci, &QIec104Apci::dataTransferChanged, this, &QIec104Connection::dataTransferChanged);
    connect(_apci, &QIec104Apci::queueSpaceAvailable, this, &QIec104Connection::queueSpaceAvailable);
    connect(_apci, &QIec104Apci::errorOccurred, this, &QIec104Connection::finish);
    if (client) {
        _apci->beginConnect();
    } else {
        _apci->connected();
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        // An accepted socket may already contain data. Let sessionOpened run first.
        QMetaObject::invokeMethod(this, &QIec104Connection::readAvailable, Qt::QueuedConnection);
    }
}

void QIec104Connection::readAvailable()
{
    if (isConnected() && _socket->bytesAvailable()) {
        const auto bytes = _socket->readAll();
        _apci->receiveBytes(bytes);
    }
}

bool QIec104Connection::testConnection()
{
    return isConnected() && _apci->testConnection();
}

bool QIec104Connection::trySendAsdu(const QIecAsdu &asdu)
{
    if (!isConnected()) {
        emit errorOccurred(QStringLiteral("IEC 104 connection is not open"));
        return false;
    }
    QString error;
    QIecAsduValidator validator;
    validator.profile = QIecAsduValidator::Profile::Iec104;
    if (!validator.validate(asdu, &error)) {
        emit errorOccurred(error);
        return false;
    }
    const auto bytes = QIecAsduCodec{}.encode(asdu, validator.parameters, &error);
    if (!bytes || !_apci->sendPayload(*bytes)) {
        emit errorOccurred(bytes ? QStringLiteral("IEC 104 send queue is full") : error);
        return false;
    }
    return isConnected();
}

void QIec104Connection::sendAsdu(const QIecAsdu &asdu)
{
    trySendAsdu(asdu);
}

void QIec104Connection::close()
{
    finish();
}

void QIec104Connection::finish(const QString &error)
{
    if (!_socket || _closing)
        return;
    _closing = true;
    _socket->disconnect(this);
    _apci->disconnected();
    _apci->disconnect(this);
    _socket->abort();
    // A socket or APCI callback may still be on the stack.
    _apci->deleteLater();
    if (!error.isEmpty())
        emit errorOccurred(error);
    _apci = nullptr;
    _socket = nullptr;
    _closing = false;
    emit closed();
}
