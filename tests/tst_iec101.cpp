// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "tcp_test_p.h"
#include "qiec101linklayer_p.h"
#include <QtIec101/qiec101master.h>
#include <QtIec101/qiec101slave.h>
#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtIec60870Core/qiecservices.h>
#include <cstring>

namespace {
using Params = QIec101Parameters;
using Priority = Params::DataClass;
using Frame = QIec101Frame;
using Parser = QIec101Parser;
using Link = QIec101LinkLayer;
using State = QIecTransaction::State;

void frames()
{
    CHECK(Frame{0x49, 1}.encode(1) == QByteArray::fromHex("1049014a16"));
    CHECK(Frame{0x40, 0x1234}.encode(2) == QByteArray::fromHex("104034128616"));
    CHECK(Frame{0x73, 1, QByteArray::fromHex("0102")}.encode(1) == QByteArray::fromHex("68040468730101027716"));
    CHECK(Frame{0, 0, {}, true}.encode(1) == QByteArray::fromHex("e5"));
    CHECK(Frame{0x73, 1, QByteArray(253, 'x')}.encode(2).isEmpty());
    CHECK(Frame{0x49, 256}.encode(1).isEmpty());
    for (int width = 0; width <= 2; ++width) {
        const Frame large{0x73, 1, QByteArray(254 - width, char(0x68))};
        const auto bytes = large.encode(width) + Frame{0, 1}.encode(width) + QByteArray::fromHex("e5");
        for (int split = 0; split <= bytes.size(); ++split) {
            Parser parser;
            QList<Frame> decoded;
            for (auto part : {QByteArrayView(bytes).first(split), QByteArrayView(bytes).sliced(split)}) {
                Frame frame;
                while (true) {
                    const auto result = parser.next(part, width, frame);
                    if (result == Parser::More)
                        break;
                    CHECK(result == Parser::Ready);
                    decoded.append(frame);
                }
            }
            CHECK(decoded.size() == 3 && decoded.first().data == large.data);
            CHECK(decoded.at(1).address == (width ? 1 : 0) && decoded.last().single && !parser.partial());
        }
    }
    for (auto hex : {"ff", "68040368", "68040410", "1049010016", "1049014a15", "68040468730101020016"}) {
        Parser parser;
        Frame frame;
        const auto bytes = QByteArray::fromHex(hex);
        QByteArrayView part(bytes);
        CHECK(parser.next(part, 1, frame) == Parser::Invalid);
    }
}

void secondary()
{
    Params p;
    Link slave(false, p);
    QList<QByteArray> replies;
    int delivered = 0;
    QObject::connect(&slave, &Link::frameReady, [&](QByteArray data) { replies.append(data); });
    QObject::connect(&slave, &Link::userDataReceived, [&](quint16, QByteArray) { ++delivered; });
    slave.start();
    auto request = [&](quint8 control, QByteArray data = {}, quint16 address = 1) {
        slave.receiveBytes(Frame{control, address, data}.encode(1));
    };
    request(0x49, {}, 2);
    request(0x43, "invalid FCV");
    CHECK(replies.isEmpty());
    request(0x49);
    CHECK(replies.takeFirst() == Frame{11, 1}.encode(1));
    request(0x40);
    CHECK(replies.takeFirst() == Frame{0, 1}.encode(1));
    request(0x73, "x");
    request(0x73, "x");
    CHECK(delivered == 1 && replies.size() == 2 && replies.first() == replies.last());
    CHECK(slave.send(1, "urgent", Priority::Class1) && slave.send(1, "normal", Priority::Class2));
    request(0x5b);
    CHECK(replies.last() == Frame{0x28, 1, "normal"}.encode(1));
    request(0x5b);
    CHECK(replies.last() == Frame{0x28, 1, "normal"}.encode(1));
    request(0x7a);
    CHECK(replies.last() == Frame{8, 1, "urgent"}.encode(1));
    request(0x5a);
    CHECK(replies.last() == Frame{9, 1}.encode(1));
    const auto count = replies.size();
    request(0x44, "global", 255);
    CHECK(delivered == 2 && replies.size() == count);
}

void priority()
{
    Params p;
    p.pollIntervalMs = 1000;
    Link master(true, p);
    QList<int> codes;
    QObject::connect(&master, &Link::frameReady, [&](QByteArray bytes) {
        const auto fn = bytes.at(bytes[0] == 0x10 ? 1 : 4) & 15;
        codes.append(fn);
        if (fn == 9)
            master.receiveBytes(Frame{11, 1}.encode(1));
        else if (fn == 0)
            master.receiveBytes(Frame{0x20, 1}.encode(1));
        else if (fn == 10)
            master.receiveBytes(Frame{8, 1, "alarm"}.encode(1));
    });
    master.start();
    CHECK(master.send(1, "request", Priority::Class1));
    WAIT(codes.size() == 4);
    CHECK(codes == QList<int>{9, 0, 10, 3});
}

void retry()
{
    Params p;
    p.responseTimeoutMs = 20;
    p.pollIntervalMs = 10;
    p.singleCharAck = true;
    Link master(true, p), slave(false, p);
    QList<QByteArray> sent;
    int delivered = 0, busy = 0, lost = 0;
    QObject::connect(&master, &Link::frameReady, [&](QByteArray bytes) {
        if (bytes.startsWith(char(0x68)))
            sent.append(bytes);
        slave.receiveBytes(bytes);
    });
    QObject::connect(&slave, &Link::frameReady, [&](QByteArray bytes) {
        if (bytes == Frame{0x11, 1}.encode(1)) {
            ++busy;
            slave.setBusy(false);
        } else if (bytes == QByteArray::fromHex("e5") && !sent.isEmpty() && !lost) {
            ++lost;
            return;
        }
        master.receiveBytes(bytes);
    });
    QObject::connect(&slave, &Link::userDataReceived, [&](quint16, QByteArray) { ++delivered; });
    slave.start();
    master.start();
    WAIT(master.ready(1));
    slave.setBusy(true);
    CHECK(master.send(1, "command", Priority::Class1));
    WAIT(sent.size() == 3);
    CHECK(busy == 1 && lost == 1 && delivered == 1 && sent[0] == sent[1] && sent[1] == sent[2]);
    CHECK(master.send(1, "next", Priority::Class1));
    WAIT(delivered == 2);
    CHECK((sent[0].at(4) ^ sent.last().at(4)) == 0x20);

    Link silent(true, p);
    int attempts = 0, errors = 0;
    QObject::connect(&silent, &Link::frameReady, [&](QByteArray) { ++attempts; });
    QObject::connect(&silent, &Link::errorOccurred, [&](quint16, QString) { ++errors; });
    silent.start();
    WAIT(errors == 1);
    CHECK(attempts == p.maxRetries + 1 && !silent.ready(1));
}

class Wire : public QIODevice
{
public:
    Wire() { CHECK(open(ReadWrite | Unbuffered)); }
    QList<Wire *> peers;
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return _input.size() + QIODevice::bytesAvailable(); }
    qint64 readData(char *data, qint64 size) override
    {
        const auto n = qMin<qint64>(_input.size(), size);
        std::memcpy(data, _input.constData(), n);
        _input.remove(0, n);
        return n;
    }
    qint64 writeData(const char *data, qint64 size) override
    {
        const auto n = qMin<qint64>(3, size);
        for (auto *peer : peers) {
            peer->_input.append(data, n);
            emit peer->readyRead();
        }
        return n;
    }
private:
    QByteArray _input;
};

void serve(QIecSlaveApplication &slave, qint16 value)
{
    QObject::connect(&slave, &QIecSlaveApplication::serviceRequested,
                     [&slave, value](quint64 id, QIecAsdu a) {
        CHECK(a.typeId == QIecTypeId::C_RD_NA_1);
        CHECK(slave.respondToRead(id, QIecTypeId::M_ME_NB_1, QIecScaledValue{value, {}}));
    });
}

void checkRead(QIecTransaction::Handle tx, int value)
{
    CHECK(tx);
    WAIT(tx->isFinished());
    CHECK(tx->state() == State::Completed && tx->lastResponse());
    CHECK(std::get<QIecScaledValue>(tx->lastResponse()->objects.first().payload).value == value);
}

void retryStatistics()
{
    Wire bus;
    Params params;
    params.responseTimeoutMs = 20;
    params.maxRetries = 2;
    QIec101Master master;
    QList<QByteArray> frames;
    QObject::connect(&master, &QIecTransportEndpoint::frameSent,
                     [&](const QByteArray &frame) { frames.append(frame); });
    CHECK(master.openDevice(bus, params));
    WAIT(master.statistics().errors);
    const auto stats = master.statistics();
    CHECK(stats.retries == 2 && stats.errors == 1 && stats.framesSent == 3);
    CHECK(frames.size() == 3 && frames[0] == frames[1] && frames[0] == frames[2]);
    CHECK(stats.bytesSent == quint64(frames[0].size()) * 3 && !stats.bytesReceived);
    master.close();
}

void multidrop()
{
    Wire bus, left, right;
    bus.peers = {&left, &right};
    left.peers = right.peers = {&bus};
    Params p;
    p.application = {1, 1, 2, 128};
    p.pollIntervalMs = 10;
    p.queueCapacity = 1;
    QIec101Slave a, b;
    QIec101Master master;
    CHECK(a.openDevice(left, p) && master.openDevice(bus, p));
    p.linkAddress = 2;
    CHECK(b.openDevice(right, p));
    auto *second = master.addStation(2);
    CHECK(second && !master.addStation(2) && !master.addStation(255));
    QIecSlaveApplication firstSlave(a, 42, a.validator()), secondSlave(b, 42, b.validator());
    serve(firstSlave, 11);
    serve(secondSlave, 22);
    QIecMasterApplication first(master, master.validator()), other(*second, master.validator());
    WAIT(master.isLinkReady(1) && master.isLinkReady(2));
    auto tx = first.read(42, 7);
    auto tx2 = other.read(42, 7);
    checkRead(tx, 11);
    checkRead(tx2, 22);
    const auto stats = master.statistics();
    CHECK(stats.framesSent && stats.framesReceived && !stats.errors);
    CHECK(stats.bytesSent >= stats.framesSent && stats.bytesReceived >= stats.framesReceived);
    master.resetStatistics();
    CHECK(!master.statistics().framesSent && !master.statistics().bytesReceived);
    int events = 0;
    QObject::connect(&other, &QIecMasterApplication::monitoringReceived, [&](QIecAsdu) { ++events; });
    const QIecAsdu event{QIecTypeId::M_SP_NA_1, {QIecCause::Spontaneous}, 42, false,
                         {{77, QIecSinglePoint{true, {}}, {}}}};
    CHECK(b.sendClass(event, Priority::Class2));
    CHECK(!b.sendClass(event, Priority::Class2));
    CHECK(master.poll(2));
    WAIT(events == 1);
    CHECK(!master.trySendAsdu(QIecServices::timedTest(42, 1, {})));
    int broadcasts = 0, responses = 0;
    for (auto *ep : QList<QIecEndpoint *>{&master, second})
        QObject::connect(ep, &QIecEndpoint::asduReceived, [&](const QIecAsdu &a) {
            if (a.typeId == QIecTypeId::C_IC_NA_1 && a.cause.negative)
                ++responses;
        });
    for (auto *s : {&a, &b})
        QObject::connect(s, &QIecEndpoint::asduReceived, [&](QIecAsdu a) {
            if (a.commonAddress == 255)
                ++broadcasts;
        });
    CHECK(master.broadcast(QIecServices::generalInterrogation(255)));
    WAIT(broadcasts == 2 && responses == 2);
    second->close();
    CHECK(!master.isLinkReady(2) && !master.poll(2) && master.isLinkReady(1));
    CHECK(master.addStation(2));
    WAIT(master.isLinkReady(2));
    checkRead(first.read(42, 7), 11);
    bus.close();
    CHECK(!master.isOpen() && !other.read(42, 7));
    a.close();
    CHECK(left.isOpen());
}

void balancedRecovery()
{
    Params p;
    p.mode = Params::Mode::Balanced;
    p.linkTestMs = p.responseTimeoutMs = p.reconnectMs = 20;
    p.maxRetries = 0;
    Link a(true, p), b(false, p);
    bool drop = true;
    int resets = 0, failures = 0;
    QObject::connect(&a, &Link::frameReady, [&](QByteArray bytes) {
        if (drop && (bytes.at(1) & 0x4f) == 0x42)
            return;
        b.receiveBytes(bytes);
    });
    QObject::connect(&b, &Link::frameReady, [&](QByteArray bytes) { a.receiveBytes(bytes); });
    QObject::connect(&a, &Link::linkChanged, [&](quint16, bool ready) {
        if (ready)
            ++resets;
        else {
            ++failures;
            drop = false;
        }
    });
    a.start();
    b.start();
    WAIT(resets >= 2);
    CHECK(failures == 1 && a.ready(1));
}

void balanced(int width)
{
    Wire left, right;
    left.peers = {&right};
    right.peers = {&left};
    Params p;
    p.mode = Params::Mode::Balanced;
    p.linkAddressSize = quint8(width);
    p.linkAddress = 555;
    p.masterAddress = 666;
    QIec101Master master;
    QIec101Slave slave;
    CHECK(master.openDevice(left, p) && slave.openDevice(right, p));
    CHECK(!master.addStation(3) && !master.poll(555));
    QIecSlaveApplication app(slave, 42, slave.validator());
    QIecMasterApplication client(master, master.validator());
    serve(app, -25);
    WAIT(master.isLinkReady(555) && slave.isLinkReady(555));
    checkRead(client.read(42, 100000), -25);
    int events = 0;
    QObject::connect(&client, &QIecMasterApplication::monitoringReceived, [&](QIecAsdu) { ++events; });
    CHECK(app.publish({{QIecTypeId::M_SP_NA_1, {}, 42, false, {{7, QIecSinglePoint{}, {}}}}}));
    WAIT(events == 1);
}

void serial(const QString &masterPath, const QString &slavePath, bool balanced)
{
    Params p;
    p.portName = slavePath;
    p.pollIntervalMs = 20;
    p.parity = QSerialPort::NoParity;
    if (balanced)
        p.mode = Params::Mode::Balanced;
    QIec101Slave slave;
    QIec101Master master;
    for (auto *port : QList<QIec101Port *>{&slave, &master})
        QObject::connect(port, &QIecEndpoint::errorOccurred, [](const QString &s) { qFatal("%s", qPrintable(s)); });
    slave.open(p);
    p.portName = masterPath;
    master.open(p);
    QIecSlaveApplication app(slave, 42, slave.validator());
    QIecMasterApplication client(master, master.validator());
    serve(app, -1234);
    WAIT(master.isLinkReady(1) && slave.isLinkReady(1));
    checkRead(client.read(42, 7), -1234);
    master.close();
    slave.close();
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 4) {
        serial(app.arguments().at(1), app.arguments().at(2), app.arguments().at(3) == "balanced");
        return 0;
    }
    frames();
    secondary();
    priority();
    retry();
    retryStatistics();
    multidrop();
    balancedRecovery();
    balanced(0);
    balanced(2);
}
