// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104client.h>
#include <QtNetwork/QTcpSocket>
#ifdef QIEC104_HAS_TLS
#include <QtNetwork/QSslSocket>
#endif
#include "qiec104apci_p.h"

QIec104Client::QIec104Client(QObject *parent)
    : QIec104Connection(parent)
{
}

void QIec104Client::connectToHost(const QString &host, quint16 port,
                                  const QIec104ConnectionParameters &parameters)
{
    if (apci() || host.trimmed().isEmpty() || !port || !parameters.isValid()) {
        emit errorOccurred(QStringLiteral("Invalid IEC 104 destination, parameters or connection state"));
        return;
    }
    QTcpSocket *socket = nullptr;
#ifdef QIEC104_HAS_TLS
    if (parameters.tls) {
        if (!QSslSocket::supportsSsl()) {
            emit errorOccurred(QStringLiteral("No TLS backend available"));
            return;
        }
        auto *secure = new QSslSocket;
        auto config = *parameters.tls;
        config.setPeerVerifyMode(QSslSocket::VerifyPeer);
        if (config.protocol() != QSsl::TlsV1_2 && config.protocol() != QSsl::TlsV1_3
            && config.protocol() != QSsl::TlsV1_3OrLater)
            config.setProtocol(QSsl::TlsV1_2OrLater);
        secure->setSslConfiguration(config);
        socket = secure;
    }
#endif
    if (!socket)
        socket = new QTcpSocket;
    attach(socket, parameters, true);
    connect(apci(), &QIec104Apci::stopConfirmed, this, &QIec104Client::stopConfirmed);
    const auto ready = [this, socket, link = apci(), autoStart = parameters.autoStart] {
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        link->connected();
        if (autoStart)
            link->startTransfer();
        if (apci() != link)
            return;
        emit opened();
        if (apci() == link)
            emit connected();
    };
#ifdef QIEC104_HAS_TLS
    if (auto *secure = qobject_cast<QSslSocket *>(socket)) {
        connect(secure, &QSslSocket::encrypted, this, ready);
        secure->connectToHostEncrypted(host, port, parameters.tlsPeerName.isEmpty() ? host : parameters.tlsPeerName);
        return;
    }
#endif
    connect(socket, &QTcpSocket::connected, this, ready);
    socket->connectToHost(host, port);
}

bool QIec104Client::startTransfer()
{
    return isConnected() && apci()->startTransfer();
}

bool QIec104Client::stopTransfer()
{
    return isConnected() && apci()->stopTransfer();
}
