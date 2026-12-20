// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104client.h>
#include <QtNetwork/QTcpSocket>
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
    auto *socket = new QTcpSocket;
    attach(socket, parameters, true);
    connect(apci(), &QIec104Apci::stopConfirmed, this, &QIec104Client::stopConfirmed);
    connect(socket, &QTcpSocket::connected, this, [this, socket, link = apci(), parameters] {
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        link->connected();
        if (parameters.autoStart)
            link->startTransfer();
        if (apci() != link)
            return;
        emit opened();
        if (apci() == link)
            emit connected();
    });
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
