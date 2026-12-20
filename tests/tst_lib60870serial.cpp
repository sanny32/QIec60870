// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "tcp_test_p.h"
#include <QtIec101/qiec101master.h>
#include <QtIec101/qiec101slave.h>
#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecslaveapplication.h>
#include <cs101_slave.h>
#include <cs101_master.h>

namespace {
bool readObject(void *, IMasterConnection connection, CS101_ASDU request, int ioa)
{
    CHECK(ioa == 7 && CS101_ASDU_getCA(request) == 42);
    auto params = IMasterConnection_getApplicationLayerParameters(connection);
    auto data = CS101_ASDU_create(params, false, CS101_COT_REQUEST, 0, 42, false, false);
    auto point = SinglePointInformation_create(nullptr, 7, true, 0);
    CHECK(data && point && CS101_ASDU_addInformationObject(data, reinterpret_cast<InformationObject>(point)));
    SinglePointInformation_destroy(point);
    CHECK(IMasterConnection_sendASDU(connection, data));
    CS101_ASDU_destroy(data);
    return true;
}

bool receive(void *context, int, CS101_ASDU a)
{
    CHECK(CS101_ASDU_getTypeID(a) == M_SP_NA_1 && CS101_ASDU_getCA(a) == 42);
    CHECK(CS101_ASDU_getCOT(a) == CS101_COT_REQUEST && CS101_ASDU_getNumberOfElements(a) == 1);
    auto io = CS101_ASDU_getElement(a, 0);
    CHECK(io && InformationObject_getObjectAddress(io) == 7);
    CHECK(SinglePointInformation_getValue(reinterpret_cast<SinglePointInformation>(io)));
    InformationObject_destroy(io);
    *static_cast<bool *>(context) = true;
    return true;
}

void qtMaster(const QIec101Parameters &p, SerialPort port, CS101_AppLayerParameters params)
{
    auto peer = CS101_Slave_create(port, nullptr, params, IEC60870_LINK_LAYER_UNBALANCED);
    CHECK(peer);
    CS101_Slave_setLinkLayerAddress(peer, 1);
    CS101_Slave_setReadHandler(peer, readObject, nullptr);
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, [peer] { CS101_Slave_run(peer); });
    driver.start(2);
    QIec101Master master;
    master.open(p);
    CHECK(master.isOpen());
    QIecMasterApplication app(master, master.validator());
    WAIT(master.isLinkReady(1));
    auto tx = app.read(42, 7);
    CHECK(tx);
    WAIT(tx->isFinished());
    CHECK(tx->state() == QIecTransaction::State::Completed && tx->lastResponse());
    const auto &object = tx->lastResponse()->objects.first();
    CHECK(object.address == 7 && std::get<QIecSinglePoint>(object.payload).value);
    driver.stop();
    CS101_Slave_destroy(peer);
}

void qtSlave(const QIec101Parameters &p, SerialPort port, CS101_AppLayerParameters params)
{
    QIec101Slave slave;
    slave.open(p);
    CHECK(slave.isOpen());
    QIecSlaveApplication app(slave, 42, slave.validator());
    QObject::connect(&app, &QIecSlaveApplication::serviceRequested, [&](quint64 id, QIecAsdu a) {
        CHECK(a.typeId == QIecTypeId::C_RD_NA_1 && a.objects.first().address == 7);
        CHECK(app.respondToRead(id, QIecTypeId::M_SP_NA_1, QIecSinglePoint{true, {}}));
    });
    auto peer = CS101_Master_create(port, nullptr, params, IEC60870_LINK_LAYER_UNBALANCED);
    CHECK(peer);
    bool received = false;
    CS101_Master_setASDUReceivedHandler(peer, receive, &received);
    CS101_Master_addSlave(peer, 1);
    CS101_Master_useSlaveAddress(peer, 1);
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, [peer] { CS101_Master_run(peer); });
    driver.start(2);
    WAIT(slave.isLinkReady(1) && CS101_Master_isChannelReady(peer, 1));
    CS101_Master_sendReadCommand(peer, 42, 7);
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, [peer] {
        if (CS101_Master_isChannelReady(peer, 1))
            CS101_Master_pollSingleSlave(peer, 1);
    });
    poll.start(50);
    WAIT(received);
    driver.stop();
    poll.stop();
    CS101_Master_destroy(peer);
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    CHECK(argc == 4);
    QIec101Parameters p;
    p.portName = app.arguments().at(1);
    p.parity = QSerialPort::NoParity;
    p.pollIntervalMs = 30;
    auto port = SerialPort_create(argv[2], 9600, 8, 'N', 1);
    CHECK(port && SerialPort_open(port));
    sCS101_AppLayerParameters params{1, 1, 2, 0, 2, 3, 249};
    if (app.arguments().at(3) == "master")
        qtMaster(p, port, &params);
    else
        qtSlave(p, port, &params);
    SerialPort_close(port);
    SerialPort_destroy(port);
}
