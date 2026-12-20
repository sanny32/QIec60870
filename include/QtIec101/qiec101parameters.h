// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIec60870Core/qiecapplicationparameters.h>
#include <QtSerialPort/QSerialPort>

struct QIec101Parameters
{
    enum class Mode { Balanced, Unbalanced };

    QString portName;
    qint32 baudRate = QSerialPort::Baud9600;
    QSerialPort::Parity parity = QSerialPort::EvenParity;
    Mode mode = Mode::Unbalanced;
    quint8 linkAddressSize = 1;
    quint16 linkAddress = 1;
    QIecApplicationParameters application;
};
