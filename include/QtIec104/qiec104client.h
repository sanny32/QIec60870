// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104connectionparameters.h"
#include <QtIec60870Core/qiecendpoint.h>

class QIec104Client : public QIecEndpoint
{
    Q_OBJECT

public:
    using QIecEndpoint::QIecEndpoint;

    virtual void connectToHost(const QString &host, quint16 port = 2404,
                               const QIec104ConnectionParameters &parameters = {}) = 0;

signals:
    void connected();
};
