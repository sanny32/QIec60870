// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec101port.h"

class QIec101Master : public QIec101Port
{
    Q_OBJECT
public:
    explicit QIec101Master(QObject *parent = nullptr);
    // The port owns additional endpoints. Closing one removes only that station.
    QIecEndpoint *addStation(quint16 address);
    bool poll(quint16 address, DataClass priority = DataClass::Class2);
    bool broadcast(const QIecAsdu &asdu);
};
