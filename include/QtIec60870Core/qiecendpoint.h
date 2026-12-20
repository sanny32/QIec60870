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
    virtual void close() = 0;

signals:
    void asduReceived(const QIecAsdu &asdu);
    void errorOccurred(const QString &message);
    void closed();
};
