// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>

// One APCI state machine per TCP connection.
class QIec104Apci : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;
    virtual void receiveBytes(QByteArrayView bytes) = 0;
    virtual void sendPayload(QByteArrayView asdu) = 0;

signals:
    void apduReady(const QByteArray &apdu);
    void payloadReceived(const QByteArray &asdu);
    void dataTransferChanged(bool active);
};
