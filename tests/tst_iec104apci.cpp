// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "qiec104apci_p.h"
#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>

namespace {
#define CHECK(...) do { if (!(__VA_ARGS__)) qFatal("Line %d: %s", __LINE__, #__VA_ARGS__); } while (false)
using F = QIec104Apdu;
using Link = QIec104Apci;
using Role = Link::Role;
using State = Link::State;

void codec()
{
    const F i{F::Information, 0x1234, 32767, QByteArray::fromHex("640106002a0000000014")};
    CHECK(i.encode() == QByteArray::fromHex("680e6824feff640106002a0000000014"));
    CHECK(F{F::Supervisory, 0, 0x2345}.encode() == QByteArray::fromHex("680401008a46"));
    const F max{F::Information, 32767, 0, QByteArray(249, 'x')};
    CHECK(max.encode().size() == 255);
    CHECK(F::decode(max.encode())->payload == max.payload);
    CHECK(F{F::Information, 0, 0, QByteArray(250, 'x')}.encode().isEmpty());
    CHECK(F{F::Information, 32768, 0, "x"}.encode().isEmpty());
    CHECK(F{F::Supervisory, 0, 32768}.encode().isEmpty());
    CHECK(F{F::StartAct, 0, 1}.encode().isEmpty());
    for (auto type : {F::StartAct, F::StartCon, F::StopAct, F::StopCon, F::TestAct, F::TestCon}) {
        auto frame = F{type}.encode();
        CHECK(frame.size() == 6 && F::decode(frame)->type == type);
    }
    for (auto hex : {"", "6804", "670407000000", "6803000000", "680400000000",
                     "680401010000", "680401000100", "68050100000000", "680407000100",
                     "680407010000", "68040f000000", "68050300000022", "68050000010011",
                     "68040700000000", "680507000000"}) {
        CHECK(!F::decode(QByteArray::fromHex(hex)));
    }
}

struct Peer {
    qint64 time = 0;
    Link link;
    QList<QByteArray> frames, received;
    QList<bool> activity;
    QString error;
    int space = 0;

    explicit Peer(Role role = Role::Client, QIec104ConnectionParameters params = {})
        : link(role, params, nullptr, [this] { return time; })
    {
        QObject::connect(&link, &Link::apduReady, [this](QByteArray bytes) { frames.append(bytes); });
        QObject::connect(&link, &Link::payloadReceived, [this](QByteArray data) { received.append(data); });
        QObject::connect(&link, &Link::dataTransferChanged, [this](bool on) { activity.append(on); });
        QObject::connect(&link, &Link::errorOccurred, [this](QString s) { error = s; });
        QObject::connect(&link, &Link::queueSpaceAvailable, [this] { ++space; });
    }

    void advance(int millis)
    {
        time += millis;
        link.checkTimeouts();
    }

    void feed(F frame) { link.receiveBytes(frame.encode()); }

    void activate()
    {
        CHECK(link.connected() && link.startTransfer());
        CHECK(frames.takeFirst() == QByteArray::fromHex("680407000000"));
        feed({F::StartCon});
        CHECK(link.state() == State::Active);
    }
};

void stream()
{
    const QByteArray data = *QIecAsduCodec{}.encode(QIecServices::generalInterrogation(42), {});
    const auto bytes = F{F::StartAct}.encode() + F{F::Information, 0, 0, data}.encode()
        + F{F::Information, 1, 0, QByteArray(249, 'x')}.encode() + F{F::TestAct}.encode();
    for (int chunk = 1; chunk <= bytes.size(); ++chunk) {
        Peer server(Role::Server);
        CHECK(server.link.connected());
        for (int n = 0; n < bytes.size(); n += chunk)
            server.link.receiveBytes(QByteArrayView(bytes).sliced(n, qMin<qsizetype>(chunk, bytes.size() - n)));
        CHECK(server.received == QList<QByteArray>{data, QByteArray(249, 'x')});
        CHECK(server.frames == QList<QByteArray>{F{F::StartCon}.encode(), F{F::TestCon}.encode()});
    }
    for (auto hex : {"69", "6803", "68fe", "68ff", "680401010000"}) {
        Peer peer;
        peer.activate();
        peer.link.receiveBytes(QByteArray::fromHex(hex) + F{F::TestAct}.encode());
        CHECK(peer.link.state() == State::Failed && peer.frames.isEmpty());
        CHECK(!peer.error.isEmpty() && !peer.link.sendPayload("x"));
    }
}

void flow()
{
    QIec104ConnectionParameters p;
    p.k = p.w = 2;
    p.maxQueuedAsdus = 2;
    Peer a(Role::Client, p);
    CHECK(!a.link.sendPayload("x"));
    a.activate();
    CHECK(!a.link.sendPayload({}) && !a.link.sendPayload(QByteArray(250, 'x')));
    for (auto text : {"a", "b", "c", "d"})
        CHECK(a.link.sendPayload(QByteArray(text)));
    CHECK(!a.link.sendPayload("e") && a.link.queued() == 2 && a.link.outstanding() == 2);
    a.feed({F::Supervisory, 0, 0});
    CHECK(a.frames.size() == 2);
    a.feed({F::Information, 0, 1, "reply"});
    CHECK(a.frames.last() == F{F::Information, 2, 1, "c"}.encode());
    CHECK(a.space == 1 && a.link.queued() == 1);
    a.feed({F::Supervisory, 0, 3});
    CHECK(a.frames.last() == F{F::Information, 3, 1, "d"}.encode());
    a.feed({F::Information, 1, 4, "1"});
    CHECK(a.link.outstanding() == 0 && a.frames.size() == 4);
    a.feed({F::Information, 2, 4, "2"});
    CHECK(a.frames.last() == F{F::Supervisory, 0, 3}.encode());
    a.feed({F::Supervisory, 0, 3});
    CHECK(a.link.state() == State::Failed && a.error.contains("N(R)"));
}

void controls()
{
    Peer server(Role::Server);
    CHECK(server.link.connected() && !server.link.startTransfer());
    CHECK(server.link.sendPayload("queued") && server.frames.isEmpty());
    server.feed({F::TestAct});
    server.feed({F::StartAct});
    CHECK(server.frames.size() == 3 && server.frames.last() == F{F::Information, 0, 0, "queued"}.encode());
    server.feed({F::StopAct});
    CHECK(server.link.state() == State::Stopping && server.frames.size() == 3);
    server.feed({F::Supervisory, 0, 1});
    CHECK(server.link.state() == State::Stopped && server.frames.last() == F{F::StopCon}.encode());
    server.feed({F::StartAct});
    CHECK(server.link.sendPayload("next"));
    CHECK(server.frames.last() == F{F::Information, 1, 0, "next"}.encode());
    server.link.receiveBytes(QByteArray::fromHex("6804"));
    server.link.disconnected();
    CHECK(server.link.connected());
    server.feed({F::StartAct});
    CHECK(server.link.sendPayload("reset"));
    CHECK(server.frames.last() == F{F::Information, 0, 0, "reset"}.encode());

    Peer client;
    client.activate();
    CHECK(client.link.stopTransfer());
    client.feed({F::StopCon});
    CHECK(client.link.sendPayload("discard me"));
    client.link.disconnected();
    CHECK(client.link.queued() == 0);
    client.frames.clear();
    client.activity.clear();
    client.activate();
    client.feed({F::Information, 0, 0, "before"});
    CHECK(client.link.stopTransfer());
    CHECK(client.frames == QList<QByteArray>{F{F::Supervisory, 0, 1}.encode(), F{F::StopAct}.encode()});
    client.feed({F::Information, 1, 0, "in flight"});
    CHECK(client.frames.last() == F{F::Supervisory, 0, 2}.encode());
    client.feed({F::StopCon});
    CHECK(client.link.state() == State::Stopped && client.activity == QList<bool>{true, false});
    client.feed({F::Information, 2, 0, "late"});
    CHECK(client.link.state() == State::Failed && client.received.size() == 2);
}

void timers()
{
    QIec104ConnectionParameters invalid;
    invalid.t2 = invalid.t1;
    CHECK(!invalid.isValid());
    invalid = {};
    invalid.k = 0;
    CHECK(!invalid.isValid());

    Peer connecting;
    CHECK(connecting.link.beginConnect());
    connecting.advance(29999);
    CHECK(connecting.link.state() == State::Connecting);
    connecting.advance(1);
    CHECK(connecting.error.startsWith("t0"));

    Peer start;
    CHECK(start.link.connected() && start.link.startTransfer());
    start.advance(15000);
    CHECK(start.error.startsWith("t1"));

    Peer data;
    data.activate();
    CHECK(data.link.sendPayload("a"));
    data.advance(5000);
    CHECK(data.link.sendPayload("b"));
    data.advance(9000);
    data.feed({F::Supervisory, 0, 1});
    data.advance(5999);
    CHECK(data.error.isEmpty());
    data.advance(1);
    CHECK(data.error.startsWith("t1"));

    Peer piggyback;
    piggyback.activate();
    piggyback.feed({F::Information, 0, 0, "a"});
    piggyback.advance(9000);
    CHECK(piggyback.link.sendPayload("reply"));
    CHECK(piggyback.frames.takeFirst() == F{F::Information, 0, 1, "reply"}.encode());
    piggyback.advance(1000);
    CHECK(piggyback.frames.isEmpty());

    Peer stop;
    stop.activate();
    CHECK(stop.link.stopTransfer());
    stop.advance(5000);
    CHECK(stop.link.testConnection());
    stop.feed({F::TestCon});
    stop.advance(10000);
    CHECK(stop.error.startsWith("t1"));

    Peer delayed;
    delayed.activate();
    delayed.feed({F::Information, 0, 0, "a"});
    delayed.advance(9999);
    delayed.feed({F::Information, 1, 0, "b"});
    CHECK(delayed.frames.isEmpty());
    delayed.advance(1);
    CHECK(delayed.frames.takeFirst() == F{F::Supervisory, 0, 2}.encode());
    delayed.advance(19998);
    CHECK(delayed.frames.isEmpty());
    delayed.advance(1);
    CHECK(delayed.frames.takeFirst() == F{F::TestAct}.encode());
    CHECK(!delayed.link.testConnection());
    delayed.feed({F::TestCon});
    delayed.advance(20000);
    CHECK(delayed.frames.takeFirst() == F{F::TestAct}.encode());
    delayed.feed({F::TestAct});
    CHECK(delayed.frames.takeFirst() == F{F::TestCon}.encode());
    delayed.advance(15000);
    CHECK(delayed.error.startsWith("t1"));
}

void invalidFrames()
{
    for (F frame : {F{F::Information, 1, 0, "gap"}, F{F::Supervisory, 0, 1},
                    F{F::StartCon}, F{F::StopCon}, F{F::TestCon}}) {
        Peer peer;
        peer.activate();
        peer.feed(frame);
        CHECK(peer.link.state() == State::Failed && peer.received.isEmpty());
    }
}

void wrapAround()
{
    QIec104ConnectionParameters p;
    p.k = p.w = 1;
    Link a(Role::Client, p, nullptr, [] { return 0; });
    Link b(Role::Server, p, nullptr, [] { return 0; });
    QObject::connect(&a, &Link::apduReady, &b, [&](const QByteArray &frame) { b.receiveBytes(frame); });
    QObject::connect(&b, &Link::apduReady, &a, [&](const QByteArray &frame) { a.receiveBytes(frame); });
    int count = 0;
    QObject::connect(&b, &Link::payloadReceived, [&](const QByteArray &) { ++count; });
    CHECK(a.connected() && b.connected() && a.startTransfer());
    for (int i = 0; i < 32769; ++i)
        CHECK(a.sendPayload("x"));
    CHECK(a.outstanding() == 0 && count == 32769);
    CHECK(a.stopTransfer() && a.state() == State::Stopped && b.state() == State::Stopped);
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    codec();
    stream();
    flow();
    controls();
    timers();
    invalidFrames();
    wrapAround();
}
