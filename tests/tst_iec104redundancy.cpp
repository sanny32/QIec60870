// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "tcp_test_p.h"
#include <QtIec104/qiec104redundantclient.h>
#include <QtIec104/qiec104server.h>
#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtNetwork/QTcpSocket>

namespace {
const QString host = QStringLiteral("127.0.0.1");
using Server = QIec104Server;
using Session = QIec104ServerSession;
using Client = QIec104RedundantClient;

QIecAsdu event(quint32 address)
{
    return {QIecTypeId::M_SP_NA_1, {QIecCause::Spontaneous}, 42, false,
            {{address, QIecSinglePoint{true, {}}, {}}}};
}

void groups()
{
    Server server;
    const auto local = QHostAddress::LocalHost;
    auto *group = server.addRedundancyGroup("station", {local}, 2);
    auto *other = server.addRedundancyGroup("fallback");
    CHECK(group && other && !server.addRedundancyGroup("duplicate", {local}));
    CHECK(!server.addRedundancyGroup("station", {QHostAddress::LocalHostIPv6}));
    CHECK(!server.addRedundancyGroup("another fallback"));
    CHECK(!group->enqueue(QIecServices::generalInterrogation(42)));
    CHECK(group->enqueue(event(1)) && group->enqueue(event(2)) && !group->enqueue(event(3)));
    CHECK(other->enqueue(event(99)));
    QIec104ConnectionParameters params;
    params.k = params.w = 1;
    server.listen(local, 0, params);
    CHECK(server.isListening() && !server.addRedundancyGroup("late"));
    int available = 0;
    QObject::connect(group, &QIec104RedundancyGroup::queueSpaceAvailable, [&] { ++available; });

    // Acknowledge only the first event. The second must survive takeover.
    QTcpSocket old;
    old.connectToHost(host, server.serverPort());
    WAIT(old.state() == QAbstractSocket::ConnectedState);
    old.write(QByteArray::fromHex("680407000000"));
    WAIT(old.bytesAvailable() >= 22);
    CHECK(old.readAll() == QByteArray::fromHex("68040b000000 680e00000000 010103002a0001000001"));
    CHECK(group->activeSession() && group->activeSession()->redundancyGroup() == group);
    old.write(QByteArray::fromHex("680401000200"));
    WAIT(old.bytesAvailable() >= 16);
    CHECK(old.readAll() == QByteArray::fromHex("680e02000000 010103002a0002000001"));
    CHECK(available == 1 && group->pendingCount() == 1);

    QIec104Client next;
    QList<quint32> received;
    QObject::connect(&next, &QIecEndpoint::asduReceived, [&](const QIecAsdu &a) {
        received.append(a.objects.first().address);
    });
    next.connectToHost(host, server.serverPort(), params);
    WAIT(old.state() == QAbstractSocket::UnconnectedState && group->pendingCount() == 0);
    CHECK(received == QList<quint32>{2});
    CHECK(other->pendingCount() == 1 && !other->activeSession());
    bool stopped = false;
    QObject::connect(&next, &QIec104Client::stopConfirmed, [&] { stopped = true; });
    CHECK(next.stopTransfer());
    WAIT(stopped && !group->activeSession());
    CHECK(group->enqueue(event(3)) && next.startTransfer());
    WAIT(group->pendingCount() == 0);
    CHECK(received == QList<quint32>{2, 3});
    server.close();
    CHECK(!group->activeSession());
}

void failover()
{
    Server server;
    auto *group = server.addRedundancyGroup("main");
    QIec104ConnectionParameters params;
    params.k = params.w = 1;
    server.listen(QHostAddress::LocalHost, 0, params);
    Client client;
    QIecMasterApplication master(client);
    int requests = 0, monitoring = 0;
    QObject::connect(&server, &Server::sessionOpened, [&](Session *s) {
        QObject::connect(s, &Session::asduReceived, [&](const QIecAsdu &) { ++requests; });
    });
    QObject::connect(&master, &QIecMasterApplication::monitoringReceived, [&](QIecAsdu) { ++monitoring; });
    const Client::Destination dest{host, server.serverPort()};
    CHECK(!client.open({}) && client.open({dest, dest}, params, 100));
    WAIT(client.activeIndex() >= 0 && server.sessionCount() == 2 && client.isConnected(0) && client.isConnected(1));
    const auto initial = client.activeIndex();
    auto tx = master.read(42, 17);
    CHECK(tx);
    WAIT(requests == 1);
    group->activeSession()->close();
    WAIT(client.activeIndex() == 1 - initial && group->activeSession());
    CHECK(tx->state() == QIecTransaction::State::Disconnected);
    CHECK(group->enqueue(event(7)));
    WAIT(monitoring == 1 && !group->pendingCount() && client.isConnected(initial));
    CHECK(client.activeIndex() == 1 - initial && requests == 1);
    CHECK(master.read(42, 18));
    WAIT(requests == 2);
    group->activeSession()->close();
    WAIT(client.activeIndex() == initial);
    client.close();
    WAIT(!server.sessionCount());
    CHECK(client.activeIndex() == -1 && !client.isConnected(initial));
    CHECK(!client.trySendAsdu(QIecServices::read(42, 1)));
}

void rejectUnknown()
{
    Server server;
    CHECK(server.addRedundancyGroup("v6", {QHostAddress::LocalHostIPv6}));
    server.listen(QHostAddress::LocalHost, 0);
    QIec104Client client;
    bool closed = false;
    QObject::connect(&client, &QIecEndpoint::closed, [&] { closed = true; });
    client.connectToHost(host, server.serverPort());
    WAIT(closed);
    CHECK(!server.sessionCount());
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    groups();
    failover();
    rejectUnknown();
}
