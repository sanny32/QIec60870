// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIec60870Core/qiecapplicationparameters.h>
#include <QtSerialPort/QSerialPort>

struct QIec101Parameters
{
    enum class Mode { Balanced, Unbalanced };
    enum class DataClass { Class1, Class2 };

    QString portName;
    qint32 baudRate = QSerialPort::Baud9600;
    QSerialPort::Parity parity = QSerialPort::EvenParity;
    Mode mode = Mode::Unbalanced;
    quint8 linkAddressSize = 1;
    quint16 linkAddress = 1; // Slave address on both ends.
    QIecApplicationParameters application;
    quint16 masterAddress = 0; // Balanced only. Width zero omits both addresses.
    QSerialPort::StopBits stopBits = QSerialPort::OneStop;
    int responseTimeoutMs = 1000;
    int frameTimeoutMs = 500;
    int pollIntervalMs = 100;
    int reconnectMs = 3000;
    int linkTestMs = 15000; // Balanced idle test period, zero disables it.
    int maxRetries = 2;
    int queueCapacity = 1024; // Per station and data class.
    bool singleCharAck = false;
    bool masterDir = true; // Slave uses the opposite DIR in balanced mode.

    quint16 broadcastAddress() const { return linkAddressSize == 1 ? 255 : 65535; }
    bool isValid() const
    {
        return baudRate > 0 && linkAddressSize <= 2 && (linkAddressSize || mode == Mode::Balanced)
            && (!linkAddressSize || (linkAddress < broadcastAddress()
                && (mode != Mode::Balanced || masterAddress < broadcastAddress())))
            && application.isValid() && application.maxAsduSize <= 254 - linkAddressSize
            && responseTimeoutMs > 0 && frameTimeoutMs > 0 && pollIntervalMs > 0
            && reconnectMs > 0 && linkTestMs >= 0 && maxRetries >= 0 && queueCapacity > 0;
    }
};
