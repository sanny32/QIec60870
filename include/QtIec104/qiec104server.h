// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104connectionparameters.h"
#include "qiec104serversession.h"

class QIec104Server : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void listen(const QHostAddress &address, quint16 port = 2404,
                        const QIec104ConnectionParameters &parameters = {}) = 0;
    virtual void close() = 0;

signals:
    // The server owns each session until it closes.
    void sessionOpened(QIec104ServerSession *session);
    void errorOccurred(const QString &message);
};
