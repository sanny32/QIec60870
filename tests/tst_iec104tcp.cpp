// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104client.h>
#include <QtIec104/qiec104server.h>
#include <QtIec60870Core/qiecfilesession.h>
#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

namespace {
#define CHECK(...) do { if (!(__VA_ARGS__)) qFatal("Line %d: %s", __LINE__, #__VA_ARGS__); } while (false)
#define WAIT(...) CHECK(waitFor([&] { return (__VA_ARGS__); }))
using Client = QIec104Client;
using Server = QIec104Server;
using Session = QIec104ServerSession;
using Slave = QIecSlaveApplication;
using Master = QIecMasterApplication;
using State = QIecTransaction::State;
using T = QIecTypeId;
const QString host = QStringLiteral("127.0.0.1");

template<class Condition>
bool waitFor(Condition done)
{
    if (done())
        return true;
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (done())
            loop.quit();
    });
    poll.start(1);
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    return done();
}

void applications()
{
    Server server;
    Client client;
    QIec104ConnectionParameters params;
    params.k = params.w = 1;
    QIecAsduValidator validator;
    validator.profile = QIecAsduValidator::Profile::Iec104;
    Master master(client, validator);
    QIecFileSession files(client, 42);
    const QByteArray content = QByteArray::fromHex("0001ff").repeated(600);
    int commands = 0, events = 0, closed = 0;
    QPointer<Session> session;
    QPointer<Slave> slave;
    QObject::connect(&server, &Server::sessionOpened, [&](Session *s) {
        session = s;
        CHECK(s->isConnected() && !s->isDataTransferActive());
        CHECK(s->peerAddress().isLoopback() && s->peerPort());
        slave = new Slave(*s, 42, validator, s);
        QObject::connect(slave, &Slave::interrogationRequested, [&](quint64 id, quint8 group, quint8 oa) {
            CHECK(!group && oa == 7);
            QIecAsdu batch;
            batch.typeId = T::M_SP_NA_1;
            for (quint32 i = 0; i < 300; ++i)
                batch.objects.append({100 + i, QIecSinglePoint{true, {}}, {}});
            CHECK(slave->respondToInterrogation(id, {batch}));
        });
        QObject::connect(slave, &Slave::serviceRequested, [&](quint64 id, const QIecAsdu &a) {
            CHECK(a.typeId == T::C_RD_NA_1);
            if (a.objects.first().address == 7)
                CHECK(slave->respondToRead(id, T::M_ME_NB_1, QIecScaledValue{-123, {}}));
        });
        auto *handler = slave->commands();
        CHECK(handler->configure(7, T::C_SC_NA_1, QIecCommandHandler::Mode::SelectBeforeOperate));
        QObject::connect(handler, &QIecCommandHandler::commandRequested, [&, handler](quint64 id, QIecAsdu a) {
            CHECK(!std::get<QIecSingleCommand>(a.objects.first().payload).select);
            ++commands;
            CHECK(handler->confirm(id, true) && handler->complete(id));
        });
        auto *sender = new QIecFileSession(*s, 42, {}, s);
        QObject::connect(sender, &QIecFileSession::incomingRequest, [&, sender](quint64 id, const QIecAsdu &) {
            CHECK(sender->provideFile(id, content, 512));
        });
    });
    QObject::connect(&client, &Client::closed, [&] { ++closed; });
    QObject::connect(&master, &Master::monitoringReceived, [&](const QIecAsdu &a) {
        CHECK(a.cause.code == QIecCause::Spontaneous);
        ++events;
    });
    server.listen(QHostAddress::LocalHost, 0, params);
    CHECK(server.isListening() && server.serverPort());
    client.connectToHost(host, server.serverPort(), params);
    WAIT(client.isDataTransferActive() && session && session->isDataTransferActive());
    CHECK(client.peerPort() == server.serverPort() && client.testConnection());
    auto tx = master.interrogate(42, 0, 7);
    CHECK(tx);
    WAIT(tx->isFinished());
    CHECK(tx->state() == State::Completed && tx->objectCount() == 300);
    tx = master.read(42, 7);
    CHECK(tx);
    WAIT(tx->isFinished());
    CHECK(tx->state() == State::Completed);
    CHECK(std::get<QIecScaledValue>(tx->lastResponse()->objects.first().payload).value == -123);
    tx = master.selectAndExecute({T::C_SC_NA_1, {QIecCause::Activation}, 42, false,
                                  {{7, QIecSingleCommand{true, false, 1}, {}}}});
    CHECK(tx);
    WAIT(tx->isFinished());
    CHECK(tx->state() == State::Completed && commands == 1);
    CHECK(slave->publish({{T::M_SP_NA_1, {}, 42, false, {{7, QIecSinglePoint{}, {}}}}}));
    WAIT(events == 1);
    CHECK(files.request({42, 4, 7}));
    WAIT(!files.isBusy());
    CHECK(files.receivedFile() == content);

    tx = master.read(42, 8);
    CHECK(tx);
    client.close();
    client.close();
    CHECK(closed == 1 && tx->state() == State::Disconnected && !master.read(42, 7));
    WAIT(!session && !slave && server.sessionCount() == 0);
    client.connectToHost(host, server.serverPort(), params);
    WAIT(client.isDataTransferActive());
    tx = master.read(42, 7);
    CHECK(tx);
    WAIT(tx->isFinished());
    CHECK(tx->state() == State::Completed);
    CHECK(files.request({42, 4, 7}));
    WAIT(!files.isBusy());
    CHECK(files.receivedFile() == content);
    server.close();
    WAIT(closed == 2 && !session);
    CHECK(!server.isListening() && !client.isConnected());
}

void independentSessions()
{
    Server server;
    Client first, second;
    Master master(first);
    QList<QPointer<Session>> sessions;
    QList<quint32> addresses;
    int space = 0, stopped = 0, errors = 0;
    QObject::connect(&server, &Server::sessionOpened, [&](Session *session) {
        sessions.append(session);
        QObject::connect(session, &Session::asduReceived, [&](const QIecAsdu &a) {
            addresses.append(a.objects.first().address);
        });
    });
    QObject::connect(&first, &Client::queueSpaceAvailable, [&] { ++space; });
    QObject::connect(&first, &Client::stopConfirmed, [&] { ++stopped; });
    QObject::connect(&first, &Client::errorOccurred, [&] { ++errors; });
    QIec104ConnectionParameters params;
    params.maxQueuedAsdus = 1;
    params.autoStart = false;
    server.listen(QHostAddress::LocalHost, 0);
    first.connectToHost(host, server.serverPort(), params);
    WAIT(first.isConnected() && sessions.size() == 1);
    CHECK(!first.isDataTransferActive() && first.trySendAsdu(QIecServices::read(1, 21)));
    CHECK(!master.read(1, 22) && master.transactions()->pendingCount() == 0);
    CHECK(!first.trySendAsdu(QIecServices::test(1)) && errors == 2);
    second.connectToHost(host, server.serverPort());
    WAIT(second.isDataTransferActive() && server.sessionCount() == 2);
    second.sendAsdu(QIecServices::read(1, 11));
    WAIT(addresses.size() == 1);
    CHECK(addresses.first() == 11 && first.startTransfer());
    WAIT(addresses.size() == 2 && space == 1);
    CHECK(addresses.last() == 21 && first.stopTransfer());
    WAIT(stopped == 1);
    CHECK(!sessions.first()->isDataTransferActive() && sessions.last()->isDataTransferActive());
    CHECK(first.startTransfer());
    WAIT(first.isDataTransferActive());
    sessions.first()->close();
    WAIT(!first.isConnected() && !sessions.first() && server.sessionCount() == 1);
    CHECK(second.isDataTransferActive());
    server.close();
    WAIT(!second.isConnected());
}

void rawPeer()
{
    Server server;
    QTcpSocket socket;
    QPointer<Session> peer;
    int errors = 0, requests = 0;
    QObject::connect(&server, &Server::sessionOpened, [&](Session *s) {
        peer = s;
        QObject::connect(s, &Session::errorOccurred, [&] { ++errors; });
        QObject::connect(s, &Session::asduReceived, [&](const QIecAsdu &a) {
            CHECK(a.typeId == T::C_IC_NA_1 && a.commonAddress == 42);
            ++requests;
        });
    });
    server.listen(QHostAddress::LocalHost, 0);
    socket.connectToHost(host, server.serverPort());
    WAIT(peer && socket.state() == QAbstractSocket::ConnectedState);
    socket.write(QByteArray::fromHex("680407"));
    socket.flush();
    socket.write(QByteArray::fromHex("000000 680443000000"));
    WAIT(socket.bytesAvailable() >= 12);
    CHECK(socket.readAll() == QByteArray::fromHex("68040b000000 680483000000"));
    // A bad ASDU consumes N(S), but must not corrupt the following APDU.
    socket.write(QByteArray::fromHex("680500000000ff 680e02000000640106002a0000000014"));
    WAIT(errors == 1 && requests == 1);
    socket.write(QByteArray::fromHex("680401000200"));
    WAIT(!peer && socket.state() == QAbstractSocket::UnconnectedState);
    CHECK(errors == 2 && !server.sessionCount());
}

void failures()
{
    Server server;
    Client client;
    int listenErrors = 0, clientErrors = 0, closed = 0;
    QObject::connect(&server, &Server::errorOccurred, [&] { ++listenErrors; });
    QObject::connect(&client, &Client::errorOccurred, [&] { ++clientErrors; });
    QObject::connect(&client, &Client::closed, [&] { ++closed; });
    QIec104ConnectionParameters invalid;
    invalid.k = 0;
    server.listen(QHostAddress::LocalHost, 0, invalid);
    client.connectToHost(host, 2404, invalid);
    CHECK(!server.isListening() && listenErrors == 1 && clientErrors == 1);
    server.listen(QHostAddress::LocalHost, 0);
    const auto port = server.serverPort();
    CHECK(port);
    server.close();
    client.connectToHost(host, port);
    WAIT(closed == 1);
    CHECK(clientErrors == 2 && !client.isConnected());

    QTcpServer silent;
    CHECK(silent.listen(QHostAddress::LocalHost, 0));
    QIec104ConnectionParameters params;
    params.t1 = std::chrono::seconds(2);
    params.t2 = std::chrono::seconds(1);
    client.connectToHost(host, silent.serverPort(), params);
    WAIT(silent.hasPendingConnections());
    auto *socket = silent.nextPendingConnection();
    WAIT(socket->bytesAvailable() >= 6);
    CHECK(socket->readAll() == QByteArray::fromHex("680407000000"));
    WAIT(closed == 2);
    CHECK(clientErrors == 3 && !client.isConnected());
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    applications();
    independentSessions();
    rawPeer();
    failures();
}
