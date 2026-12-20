// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec101port.h"

class QIec101Slave : public QIec101Port
{
    Q_OBJECT
public:
    explicit QIec101Slave(QObject *parent = nullptr);
    // Normal sendAsdu uses Class 1. Use Class 2 for lower-priority measurements.
    bool sendClass(const QIecAsdu &asdu, DataClass priority);
    void setBusy(bool busy);
};
