// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "tcp_test_p.h"
#include <QtIec104/qiec104client.h>
#include <QtIec104/qiec104server.h>
#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtNetwork/QTcpServer>
#include <cs104_connection.h>
#include <cs104_slave.h>
#include <atomic>

namespace {
// lib60870-C runs its callbacks on worker threads. Keep Qt objects on the main thread.
struct Result {
    std::atomic<bool> started{false};
    std::atomic<bool> stopped{false};
    std::atomic<int> stage{0};
};

void onConnection(void *context, CS104_Connection, CS104_ConnectionEvent event)
{
    auto &result = *static_cast<Result *>(context);
    if (event == CS104_CONNECTION_STARTDT_CON_RECEIVED)
        result.started = true;
    if (event == CS104_CONNECTION_STOPDT_CON_RECEIVED)
        result.stopped = true;
}

bool onResponse(void *context, int, CS101_ASDU a)
{
    auto &stage = static_cast<Result *>(context)->stage;
    CHECK(CS101_ASDU_getCA(a) == 42 && !CS101_ASDU_isNegative(a));
    const auto cause = CS101_ASDU_getCOT(a);
    if (stage == 0) {
        CHECK(cause == CS101_COT_ACTIVATION_CON && CS101_ASDU_getTypeID(a) == C_IC_NA_1);
    } else if (stage == 1) {
        CHECK(cause == CS101_COT_INTERROGATED_BY_STATION && CS101_ASDU_getTypeID(a) == M_SP_NA_1);
        CHECK(CS101_ASDU_getNumberOfElements(a) == 1);
        auto object = CS101_ASDU_getElement(a, 0);
        CHECK(object && InformationObject_getObjectAddress(object) == 77);
        CHECK(SinglePointInformation_getValue(reinterpret_cast<SinglePointInformation>(object)));
        InformationObject_destroy(object);
    } else {
        CHECK(stage == 2 && cause == CS101_COT_ACTIVATION_TERMINATION && CS101_ASDU_getTypeID(a) == C_IC_NA_1);
    }
    ++stage;
    return true;
}

void qtServer()
{
    QIec104Server server;
    QObject::connect(&server, &QIec104Server::sessionOpened, [](QIec104ServerSession *session) {
        auto *slave = new QIecSlaveApplication(*session, 42, {}, session);
        QObject::connect(slave, &QIecSlaveApplication::interrogationRequested,
                         [slave](quint64 id, quint8 group, quint8) {
            CHECK(group == 0);
            QIecAsdu data{QIecTypeId::M_SP_NA_1, {}, 42, false, {{77, QIecSinglePoint{true, {}}, {}}}};
            CHECK(slave->respondToInterrogation(id, {data}));
        });
    });
    server.listen(QHostAddress::LocalHost, 0);
    CHECK(server.isListening());
    Result result;
    auto peer = CS104_Connection_create("127.0.0.1", server.serverPort());
    CHECK(peer);
    // Acknowledge each response before STOPDT, independently of t2.
    CS104_Connection_getAPCIParameters(peer)->w = 1;
    CS104_Connection_setConnectionHandler(peer, onConnection, &result);
    CS104_Connection_setASDUReceivedHandler(peer, onResponse, &result);
    CHECK(CS104_Connection_connect(peer));
    CS104_Connection_sendStartDT(peer);
    WAIT(result.started.load());
    CHECK(CS104_Connection_sendInterrogationCommand(peer, CS101_COT_ACTIVATION, 42, 20));
    WAIT(result.stage == 3);
    CS104_Connection_sendStopDT(peer);
    WAIT(result.stopped.load());
    CS104_Connection_destroy(peer);
    WAIT(server.sessionCount() == 0);
}

bool onInterrogation(void *, IMasterConnection connection, CS101_ASDU request, uint8_t qoi)
{
    CHECK(qoi == 20 && CS101_ASDU_getCA(request) == 42);
    CHECK(IMasterConnection_sendACT_CON(connection, request, false));
    auto params = IMasterConnection_getApplicationLayerParameters(connection);
    auto data = CS101_ASDU_create(params, false, CS101_COT_INTERROGATED_BY_STATION, 0, 42, false, false);
    CHECK(data);
    auto point = SinglePointInformation_create(nullptr, 77, true, 0);
    CHECK(point && CS101_ASDU_addInformationObject(data, reinterpret_cast<InformationObject>(point)));
    SinglePointInformation_destroy(point);
    CHECK(IMasterConnection_sendASDU(connection, data));
    CS101_ASDU_destroy(data);
    CHECK(IMasterConnection_sendACT_TERM(connection, request));
    return true;
}

void qtClient()
{
    // lib60870-C requires the TCP port before starting the listener.
    QTcpServer probe;
    CHECK(probe.listen(QHostAddress::LocalHost, 0));
    const auto port = probe.serverPort();
    probe.close();
    auto peer = CS104_Slave_create(16, 16);
    CHECK(peer);
    CS104_Slave_setLocalAddress(peer, "127.0.0.1");
    CS104_Slave_setLocalPort(peer, port);
    CS104_Slave_setInterrogationHandler(peer, onInterrogation, nullptr);
    CS104_Slave_start(peer);
    WAIT(CS104_Slave_isRunning(peer));

    QIec104Client client;
    QIecMasterApplication master(client);
    int received = 0;
    QObject::connect(master.transactions(), &QIecTransactionManager::dataReceived,
                     [&](QIecTransaction::Handle, const QIecAsdu &a) {
        CHECK(a.typeId == QIecTypeId::M_SP_NA_1 && a.objects.size() == 1);
        CHECK(a.objects.first().address == 77 && std::get<QIecSinglePoint>(a.objects.first().payload).value);
        ++received;
    });
    client.connectToHost(QStringLiteral("127.0.0.1"), port);
    WAIT(client.isDataTransferActive());
    auto tx = master.interrogate(42);
    CHECK(tx);
    WAIT(tx->isFinished());
    CHECK(tx->state() == QIecTransaction::State::Completed && received == 1);
    bool stopped = false;
    QObject::connect(&client, &QIec104Client::stopConfirmed, [&] { stopped = true; });
    CHECK(client.stopTransfer());
    WAIT(stopped);
    client.close();
    CS104_Slave_stop(peer);
    CS104_Slave_destroy(peer);
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qtServer();
    qtClient();
}
