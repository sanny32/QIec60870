// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec101/qiec101master.h>
#include <QtIec101/qiec101slave.h>
#include <QtIec60870Core/qiecasducodec.h>
#include <QtCore/QScopedValueRollback>
#include "qiec101linklayer_p.h"
#include <utility>

class QIec101Station final : public QIecEndpoint
{
public:
    QIec101Station(QIec101Port *port, quint16 address)
        : QIecEndpoint(port), _port(port), _address(address) {}

    bool trySendAsdu(const QIecAsdu &a) override
    {
        return _port && _port->enqueue(_address, a, QIec101Port::DataClass::Class1);
    }
    void sendAsdu(const QIecAsdu &a) override { trySendAsdu(a); }
    void close() override
    {
        if (!_port)
            return;
        auto *port = std::exchange(_port, nullptr);
        if (port->_stations.value(_address) == this) {
            port->_stations.remove(_address);
            port->_link->removeStation(_address);
            deleteLater();
        }
        emit closed();
    }

private:
    QIec101Port *_port;
    quint16 _address;
};

QIec101Port::QIec101Port(bool master, QObject *parent)
    : QIecTransportEndpoint(parent), _master(master)
{
}

QIec101Master::QIec101Master(QObject *parent) : QIec101Port(true, parent) {}
QIec101Slave::QIec101Slave(QObject *parent) : QIec101Port(false, parent) {}

void QIec101Port::open(const QIec101Parameters &p)
{
    if (isOpen() || !p.isValid() || p.portName.isEmpty()) {
        emit errorOccurred(QStringLiteral("Invalid IEC 101 serial parameters or port already open"));
        return;
    }
    auto *serial = new QSerialPort(p.portName, this);
    if (!serial->setBaudRate(p.baudRate) || !serial->setDataBits(QSerialPort::Data8)
        || !serial->setParity(p.parity) || !serial->setStopBits(p.stopBits)
        || !serial->setFlowControl(QSerialPort::NoFlowControl) || !serial->open(QIODevice::ReadWrite)) {
        const auto error = serial->errorString();
        delete serial;
        emit errorOccurred(error);
        return;
    }
    _serial = serial;
    connect(serial, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (_serial && error != QSerialPort::NoError && error != QSerialPort::TimeoutError)
            fail(_serial->errorString());
    });
    openDevice(*serial, p);
}

bool QIec101Port::openDevice(QIODevice &device, const QIec101Parameters &p)
{
    if (_link || !p.isValid() || !device.isReadable() || !device.isWritable() || device.isTextModeEnabled()) {
        emit errorOccurred(QStringLiteral("Expected valid parameters and an open binary IEC 101 device"));
        return false;
    }
    _parameters = p;
    _device = &device;
    _link = new QIec101LinkLayer(_master, p, this);
    connect(&device, &QIODevice::readyRead, this, &QIec101Port::readAvailable);
    connect(&device, &QIODevice::bytesWritten, this, &QIec101Port::writeAvailable);
    connect(&device, &QIODevice::aboutToClose, this, &QIec101Port::close);
    connect(&device, &QObject::destroyed, this, &QIec101Port::close);
    connect(_link, &QIec101LinkLayer::frameReady, this, [this](const QByteArray &frame) {
        if (_output.size() + _device->bytesToWrite() + frame.size() > 65536) {
            fail(QStringLiteral("IEC 101 device write backlog exceeded"));
            return;
        }
        _output.append(frame);
        emit frameSent(frame);
        writeAvailable();
    });
    connect(_link, &QIec101LinkLayer::frameReceived, this, &QIecTransportEndpoint::frameReceived);
    connect(_link, &QIec101LinkLayer::retrying, this, [this] { recordRetry(); });
    connect(_link, &QIec101LinkLayer::errorOccurred, this, [this](quint16 address, const QString &error) {
        recordError(error);
        emit linkError(address, error);
    });
    connect(_link, &QIec101LinkLayer::linkChanged, this, [this](quint16 address, bool ready) {
        if (auto *target = endpoint(address)) {
            if (ready)
                emit target->opened();
            else
                emit target->closed();
        }
        emit linkChanged(address, ready);
    });
    connect(_link, &QIec101LinkLayer::userDataReceived, this, [this](quint16 address, const QByteArray &bytes) {
        auto *target = endpoint(address);
        if (!target)
            return;
        QString error;
        const auto a = QIecAsduCodec{}.decode(bytes, _parameters.application, &error);
        if (a)
            emit target->asduReceived(*a);
        else
            emit target->errorOccurred(error);
    });
    _link->start();
    readAvailable();
    return isOpen();
}

void QIec101Port::readAvailable()
{
    while (_device && _device->bytesAvailable() > 0) {
        const auto bytes = _device->read(4096);
        if (bytes.isEmpty() || !_link)
            break;
        _link->receiveBytes(bytes);
    }
}

void QIec101Port::writeAvailable()
{
    if (_writing)
        return;
    QScopedValueRollback<bool> guard(_writing, true);
    while (_device && !_output.isEmpty()) {
        const auto written = _device->write(_output);
        if (!_device)
            return;
        if (written < 0) {
            fail(_device->errorString());
            return;
        }
        if (!written)
            break;
        _output.remove(0, written);
    }
}

void QIec101Port::fail(const QString &message)
{
    emit errorOccurred(message);
    close();
}

void QIec101Port::close()
{
    if (!_link)
        return;
    _link->stop();
    _link->disconnect(this);
    _link->deleteLater();
    _link = nullptr;
    if (_device) {
        disconnect(_device, &QIODevice::readyRead, this, &QIec101Port::readAvailable);
        disconnect(_device, &QIODevice::bytesWritten, this, &QIec101Port::writeAvailable);
        disconnect(_device, &QIODevice::aboutToClose, this, &QIec101Port::close);
        disconnect(_device, &QObject::destroyed, this, &QIec101Port::close);
    }
    _device.clear();
    if (auto *serial = std::exchange(_serial, nullptr)) {
        serial->disconnect(this);
        serial->close();
        serial->deleteLater();
    }
    _output.clear();
    const auto stations = std::exchange(_stations, {});
    for (auto *station : stations) {
        station->close();
        station->deleteLater();
    }
    emit closed();
}

QIecEndpoint *QIec101Port::endpoint(quint16 address)
{
    if (address == _parameters.linkAddress)
        return this;
    return _stations.value(address);
}

QIecEndpoint *QIec101Port::addEndpoint(quint16 address)
{
    if (!_link || !_link->addStation(address))
        return nullptr;
    auto *station = new QIec101Station(this, address);
    _stations.insert(address, station);
    connect(station, &QIecEndpoint::errorOccurred, this, [this](const QString &error) { recordError(error); });
    connect(station, &QObject::destroyed, this, [this, station, address] {
        if (_stations.value(address) == station) {
            _stations.remove(address);
            _link->removeStation(address);
        }
    });
    return station;
}

QIecEndpoint *QIec101Master::addStation(quint16 address)
{
    return addEndpoint(address);
}

bool QIec101Port::isLinkReady(quint16 address) const
{
    return _link && _link->ready(address);
}

QIecAsduValidator QIec101Port::validator() const
{
    QIecAsduValidator v;
    v.parameters = _parameters.application;
    v.profile = QIecAsduValidator::Profile::Iec101;
    return v;
}

bool QIec101Port::enqueue(quint16 address, const QIecAsdu &a, DataClass priority)
{
    auto *target = endpoint(address);
    if (!_link || !target)
        return false;
    QString error;
    if (!validator().validate(a, &error)) {
        emit target->errorOccurred(error);
        return false;
    }
    const auto data = QIecAsduCodec{}.encode(a, _parameters.application, &error);
    if (!data || !_link->send(address, *data, priority)) {
        emit target->errorOccurred(data ? QStringLiteral("IEC 101 queue full") : error);
        return false;
    }
    return true;
}

bool QIec101Port::trySendAsdu(const QIecAsdu &asdu)
{
    return enqueue(_parameters.linkAddress, asdu, DataClass::Class1);
}

void QIec101Port::sendAsdu(const QIecAsdu &asdu)
{
    trySendAsdu(asdu);
}

bool QIec101Master::poll(quint16 address, DataClass priority)
{
    return link() && link()->poll(address, priority);
}

bool QIec101Master::broadcast(const QIecAsdu &asdu)
{
    if (!link() || !validator().validate(asdu))
        return false;
    const auto bytes = QIecAsduCodec{}.encode(asdu, parameters().application);
    return bytes && link()->broadcast(*bytes);
}

bool QIec101Slave::sendClass(const QIecAsdu &asdu, DataClass priority)
{
    return enqueue(parameters().linkAddress, asdu, priority);
}

void QIec101Slave::setBusy(bool busy)
{
    if (link())
        link()->setBusy(busy);
}
