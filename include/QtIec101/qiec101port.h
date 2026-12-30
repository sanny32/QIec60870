// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec101parameters.h"
#include <QtIec60870Core/qiectransportendpoint.h>
#include <QtIec60870Core/qiecasduvalidator.h>
#include <QtCore/QPointer>
#include <QtCore/QHash>

class QIec101LinkLayer;
class QIec101Station;

// One physical line. The port itself is the endpoint for parameters.linkAddress.
class QIec101Port : public QIecTransportEndpoint
{
    Q_OBJECT
public:
    using DataClass = QIec101Parameters::DataClass;
    virtual void open(const QIec101Parameters &parameters);
    // Caller owns the already open, binary, full duplex device.
    bool openDevice(QIODevice &device, const QIec101Parameters &parameters);
    void close() override;
    bool isOpen() const { return _link != nullptr; }
    bool isLinkReady(quint16 address) const;
    QIecAsduValidator validator() const;
    bool trySendAsdu(const QIecAsdu &asdu) override;
    void sendAsdu(const QIecAsdu &asdu) override;

signals:
    void linkChanged(quint16 address, bool ready);
    void linkError(quint16 address, const QString &message);

protected:
    explicit QIec101Port(bool master, QObject *parent);
    bool enqueue(quint16 address, const QIecAsdu &asdu, DataClass priority);
    QIec101LinkLayer *link() const { return _link; }
    const QIec101Parameters &parameters() const { return _parameters; }
    QIecEndpoint *addEndpoint(quint16 address);

private:
    friend class QIec101Station;
    void readAvailable();
    void writeAvailable();
    void fail(const QString &message);
    QIecEndpoint *endpoint(quint16 address);
    bool _master;
    QIec101Parameters _parameters;
    QPointer<QIODevice> _device;
    QSerialPort *_serial = nullptr;
    QIec101LinkLayer *_link = nullptr;
    QHash<quint16, QIec101Station *> _stations;
    QByteArray _output;
    bool _writing = false;
};
