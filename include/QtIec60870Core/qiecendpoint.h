// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecasdu.h"
#include <QtCore/QObject>

class QIecEndpoint : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void sendAsdu(const QIecAsdu &asdu) = 0;
    // Transports with bounded queues can reject a request synchronously.
    virtual bool trySendAsdu(const QIecAsdu &asdu)
    {
        sendAsdu(asdu);
        return true;
    }
    virtual void close() = 0;

signals:
    // Reusable endpoints emit opened again after reconnecting.
    void opened();
    void asduReceived(const QIecAsdu &asdu);
    void errorOccurred(const QString &message);
    void closed();
};
