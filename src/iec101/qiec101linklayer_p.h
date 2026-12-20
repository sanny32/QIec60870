// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>

// Private boundary between serial framing and the shared ASDU codec.
class QIec101LinkLayer : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;
    virtual void receiveBytes(QByteArrayView bytes) = 0;
    virtual void sendUserData(quint16 linkAddress, QByteArrayView data) = 0;

signals:
    void frameReady(const QByteArray &frame);
    void userDataReceived(quint16 linkAddress, const QByteArray &data);
};
