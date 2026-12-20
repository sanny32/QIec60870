// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtNetwork/QHostAddress>
#include <QtIec60870Core/qiecendpoint.h>

class QIec104ServerSession : public QIecEndpoint
{
    Q_OBJECT

public:
    using QIecEndpoint::QIecEndpoint;

    virtual QHostAddress peerAddress() const = 0;
    virtual quint16 peerPort() const = 0;
};
