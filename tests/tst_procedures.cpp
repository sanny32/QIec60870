// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QDebug>

namespace {
#define CHECK(expr) do { if (!(expr)) qFatal("Line %d: %s", __LINE__, #expr); } while (false)
using State = QIecTransaction::State;
using Mode = QIecCommandHandler::Mode;
using C = QIecCause;
using T = QIecTypeId;
using Manager = QIecTransactionManager;
using Slave = QIecSlaveApplication;
using Master = QIecMasterApplication;

struct Wire : QIecEndpoint
{
    Wire *peer = nullptr;
    QIecApplicationParameters params;
    QList<QIecAsdu> sent;

    void sendAsdu(const QIecAsdu &a) override
    {
        const QIecAsduCodec codec;
        const auto bytes = codec.encode(a, params);
        CHECK(bytes);
        const auto frame = codec.decode(*bytes, params);
        CHECK(frame);
        sent.append(*frame);
        if (peer)
            emit peer->asduReceived(*frame);
    }
    void close() override { emit closed(); }
};

struct Pair
{
    Wire client, server;
    Master master;
    Slave slave;
    explicit Pair(QIecAsduValidator v = {})
        : master(client, v), slave(server, 42, v)
    {
        client.params = server.params = v.parameters;
        client.peer = &server;
        server.peer = &client;
    }
};

QIecAsdu command(quint32 address = 7)
{
    return {T::C_SC_NA_1, {C::Activation, 2}, 42, false,
            {{address, QIecSingleCommand{true, false, 1}, {}}}};
}

void tick()
{
    QEventLoop loop;
    QTimer::singleShot(40, &loop, &QEventLoop::quit);
    loop.exec();
}

void testInterrogation(bool serial)
{
    QIecAsduValidator validator;
    validator.profile = serial ? QIecAsduValidator::Profile::Iec101 : QIecAsduValidator::Profile::Iec104;
    if (serial)
        validator.parameters = {1, 1, 2, 24};
    Pair pair(validator);
    auto &slave = pair.slave;
    auto &master = pair.master;
    const quint8 oa = serial ? 0 : 9;
    quint8 group = 0;
    int count = 0;
    QObject::connect(&slave, &Slave::interrogationRequested,
                     [&](quint64 id, quint8 requested, quint8 originator) {
        CHECK(group == requested && originator == oa);
        if (group == 4) {
            CHECK(slave.rejectInterrogation(id));
            return;
        }
        if (group == 5) {
            CHECK(!slave.respondToInterrogation(id, {command()}));
            return;
        }
        QIecAsdu batch;
        batch.typeId = T::M_SP_NA_1;
        for (quint32 i = 0; i < (requested ? 1u : 300u); ++i)
            batch.objects.append({100 + i, QIecSinglePoint{}, {}});
        CHECK(slave.respondToInterrogation(id, {batch}));
        CHECK(!slave.respondToInterrogation(id, {}));
    });
    QObject::connect(master.transactions(), &Manager::dataReceived, [&](auto tx, const QIecAsdu &a) {
        CHECK(tx->state() == State::AwaitingTermination && a.cause.code == 20 + group);
        CHECK(a.cause.originatorAddress == oa && a.commonAddress == 42);
        for (const auto &obj : a.objects)
            CHECK(obj.address == quint32(100 + count++));
    });
    auto tx = master.interrogate(42, group, oa);
    CHECK(tx && tx->state() == State::Completed && tx->objectCount() == 300 && count == 300);
    CHECK(pair.server.sent.size() >= 5);
    CHECK(pair.server.sent.first().cause.code == C::ActivationConfirmation);
    CHECK(pair.server.sent.last().cause.code == C::ActivationTermination);
    group = 16;
    count = 0;
    tx = master.interrogate(42, group, oa);
    CHECK(tx && tx->state() == State::Completed && count == 1);
    CHECK(!master.interrogate(42, 17));
    group = 4;
    CHECK(master.interrogate(42, group, oa)->state() == State::Rejected);
    group = 5;
    CHECK(master.interrogate(42, group, oa)->state() == State::Rejected);
    CHECK(master.transactions()->pendingCount() == 0);
}

void testTransactions()
{
    Wire wire;
    Master master(wire);
    auto *manager = master.transactions();
    int unmatched = 0, finished = 0;
    QObject::connect(manager, &Manager::unmatchedAsdu, [&](const QIecAsdu &) { ++unmatched; });
    QObject::connect(manager, &Manager::finished, [&](auto tx) {
        CHECK(tx->isFinished());
        ++finished;
    });
    auto tx = master.interrogate(42, 1, 7);
    CHECK(tx && tx->state() == State::AwaitingConfirmation);
    CHECK(!master.interrogate(42, 2, 7));
    CHECK(!manager->errorString().isEmpty());
    auto ack = QIecServices::activationConfirmation(tx->request());
    auto end = QIecServices::activationTermination(tx->request());
    emit wire.asduReceived(end);
    auto wrong = ack;
    wrong.cause.originatorAddress++;
    emit wire.asduReceived(wrong);
    wrong = ack;
    wrong.cause.test = true;
    emit wire.asduReceived(wrong);
    wrong = ack;
    wrong.commonAddress++;
    emit wire.asduReceived(wrong);
    wrong = ack;
    wrong.objects[0].payload = QIecInterrogationCommand{22};
    emit wire.asduReceived(wrong);
    CHECK(unmatched == 5 && tx->state() == State::AwaitingConfirmation);
    emit wire.asduReceived(ack);
    emit wire.asduReceived(ack);
    QIecAsdu data{T::M_SP_NA_1, {C::Spontaneous, 7}, 42, false, {{1, QIecSinglePoint{}, {}}}};
    emit wire.asduReceived(data);
    data.cause.code = 22;
    emit wire.asduReceived(data);
    CHECK(unmatched == 8 && tx->objectCount() == 0);
    data.cause.code = 21;
    emit wire.asduReceived(data);
    emit wire.asduReceived(end);
    CHECK(tx->state() == State::Completed && tx->objectCount() == 1 && finished == 1);

    auto read = manager->start(QIecServices::read(42, 1, 7));
    auto other = manager->start(QIecServices::read(42, 2, 7));
    CHECK(read && other && manager->pendingCount() == 2);
    data.cause.code = C::Request;
    emit wire.asduReceived(data);
    CHECK(read->state() == State::Completed && !other->isFinished());
    emit wire.asduReceived(QIecServices::unknownInformationObjectAddress(other->request()));
    CHECK(other->state() == State::Rejected && other->lastResponse()->cause.code == 47);
    auto cancelled = master.execute(command());
    CHECK(cancelled && manager->cancel(cancelled->id()) && !manager->cancel(cancelled->id()));
    CHECK(cancelled->state() == State::Cancelled);
    CHECK(!master.interrogate(0xffff));
    auto expired = master.execute(command(), 5);
    const auto sent = wire.sent.size();
    tick();
    CHECK(expired->state() == State::TimedOut && wire.sent.size() == sent);
    auto pending = master.execute(command());
    auto second = master.interrogate(42);
    wire.close();
    CHECK(pending->state() == State::Disconnected && second->state() == State::Disconnected);
    CHECK(!master.interrogate(42) && manager->pendingCount() == 0 && finished == 7);
}

void testDirect()
{
    Pair pair;
    auto *handler = pair.slave.commands();
    auto &master = pair.master;
    auto a = command();
    auto missing = master.execute(a);
    CHECK(missing && missing->state() == State::Rejected && missing->lastResponse()->cause.code == 47);
    CHECK(handler->configure(7, T::C_SC_NA_1, Mode::Direct));
    CHECK(master.execute(a)->state() == State::Rejected); // no application handler
    quint64 pending = 0;
    QObject::connect(handler, &QIecCommandHandler::commandRequested,
                     [&](quint64 id, const QIecAsdu &cmd) {
        CHECK(!std::get<QIecSingleCommand>(cmd.objects.first().payload).select);
        pending = id;
    });
    CHECK(master.select(a)->state() == State::Rejected && !pending);
    auto tx = master.execute(a);
    CHECK(tx->state() == State::AwaitingConfirmation && pending && !handler->complete(pending));
    CHECK(handler->confirm(pending, true) && !handler->confirm(pending, true));
    CHECK(tx->state() == State::AwaitingTermination);
    CHECK(handler->complete(pending) && !handler->complete(pending));
    CHECK(tx->state() == State::Completed);
    tx = master.execute(a);
    CHECK(handler->confirm(pending, false) && tx->state() == State::Rejected);
    a.cause.test = true;
    const auto lastId = pending;
    CHECK(master.execute(a)->state() == State::Rejected && pending == lastId);
    tx = master.execute(command());
    pair.server.close();
    CHECK(!handler->confirm(pending, true));
    pair.client.close();
    CHECK(tx->state() == State::Disconnected);
}

void testSelection()
{
    Pair pair;
    auto &master = pair.master;
    auto *handler = pair.slave.commands();
    CHECK(handler->configure(7, T::C_SC_NA_1, Mode::SelectBeforeOperate));
    int executions = 0;
    QObject::connect(handler, &QIecCommandHandler::commandRequested,
                     [&](quint64 id, const QIecAsdu &) {
        ++executions;
        CHECK(handler->confirm(id, true));
        CHECK(handler->complete(id));
    });
    const auto a = command();
    CHECK(master.execute(a)->state() == State::Rejected);
    CHECK(master.select(a)->state() == State::Completed);
    auto wrong = a;
    wrong.cause.originatorAddress++;
    CHECK(master.execute(wrong)->state() == State::Rejected);
    CHECK(master.cancelSelection(wrong)->state() == State::Rejected);
    wrong = a;
    wrong.objects[0].payload = QIecSingleCommand{false, false, 1};
    CHECK(master.execute(wrong)->state() == State::Rejected);
    wrong.objects[0].payload = QIecSingleCommand{true, false, 2};
    CHECK(master.execute(wrong)->state() == State::Rejected);
    CHECK(!executions);
    CHECK(master.execute(a)->state() == State::Completed && executions == 1);
    CHECK(master.execute(a)->state() == State::Rejected);
    CHECK(master.select(a)->state() == State::Completed);
    CHECK(master.cancelSelection(a)->state() == State::Completed);
    CHECK(master.execute(a)->state() == State::Rejected);
    auto tx = master.selectAndExecute(a);
    CHECK(tx && tx->state() == State::Completed && executions == 2);
    CHECK(std::get<QIecSingleCommand>(tx->request().objects.first().payload).select);
    CHECK(!std::get<QIecSingleCommand>(tx->lastResponse()->objects.first().payload).select);

    CHECK(handler->setTimeouts(5, 1000));
    CHECK(master.select(a)->state() == State::Completed);
    tick();
    CHECK(master.execute(a)->state() == State::Rejected && executions == 2);
    CHECK(!handler->configure(9, T::C_BO_NA_1, Mode::SelectBeforeOperate));
    auto bits = command(9);
    bits.typeId = T::C_BO_NA_1;
    bits.objects[0].payload = QIecBitStringCommand{123};
    CHECK(!master.selectAndExecute(bits));
    CHECK(handler->configure(9, T::C_BO_NA_1, Mode::Direct));
    CHECK(master.execute(bits)->state() == State::Completed && executions == 3);
    auto setpoint = command(8);
    setpoint.typeId = T::C_SE_TC_1;
    setpoint.objects[0].payload = QIecFloatSetpoint{12.5f};
    setpoint.objects[0].timestamp = *QIecCP56Time2a::fromDateTime(QDateTime::currentDateTimeUtc());
    CHECK(handler->configure(8, T::C_SE_TC_1, Mode::SelectBeforeOperate));
    CHECK(master.selectAndExecute(setpoint)->state() == State::Completed && executions == 4);
}

void testInterruptedSelect()
{
    for (bool disconnect : {false, true}) {
        Pair pair;
        auto *manager = pair.master.transactions();
        CHECK(pair.slave.commands()->configure(7, T::C_SC_NA_1, Mode::SelectBeforeOperate));
        QObject::connect(manager, &Manager::confirmed, [&](auto handle, const QIecAsdu &) {
            CHECK(handle->state() == State::Selected);
            if (disconnect)
                pair.client.close();
            else
                CHECK(manager->cancel(handle->id()));
        });
        auto tx = pair.master.selectAndExecute(command());
        CHECK(tx && tx->state() == (disconnect ? State::Disconnected : State::Cancelled));
        CHECK(pair.client.sent.size() == 1 && manager->pendingCount() == 0);
    }

    QIecAsduValidator validator;
    validator.maxCommandAgeMs = 1000;
    Pair pair(validator);
    auto stale = command();
    stale.typeId = T::C_SC_TA_1;
    stale.objects[0].timestamp = *QIecCP56Time2a::fromDateTime(QDateTime::currentDateTimeUtc().addSecs(-60));
    CHECK(!pair.master.execute(stale) && pair.client.sent.isEmpty());
    CHECK(pair.slave.commands()->configure(7, T::C_SC_TA_1, Mode::Direct));
    emit pair.server.asduReceived(stale);
    CHECK(pair.server.sent.size() == 1 && pair.server.sent.first().cause.negative);
}

void testAsyncTimeouts()
{
    Pair pair;
    auto *handler = pair.slave.commands();
    CHECK(handler->configure(7, T::C_SC_NA_1, Mode::Direct));
    CHECK(handler->setTimeouts(100, 5));
    quint64 pending = 0;
    QObject::connect(handler, &QIecCommandHandler::commandRequested,
                     [&](quint64 id, QIecAsdu) { pending = id; });
    auto tx = pair.master.execute(command());
    tick();
    CHECK(tx->state() == State::Rejected && !handler->confirm(pending, true));
    pair.slave.setInterrogationTimeout(5);
    QObject::connect(&pair.slave, &Slave::interrogationRequested,
                     [&](quint64 id, quint8, quint8) { pending = id; });
    tx = pair.master.interrogate(42);
    tick();
    CHECK(tx->state() == State::Rejected && !pair.slave.respondToInterrogation(pending, {}));
    tx = pair.master.interrogate(42);
    CHECK(pair.master.transactions()->cancel(tx->id()));
    const auto stop = pair.master.transactions()->start(QIecServices::deactivation(tx->request()));
    CHECK(stop && stop->state() == State::Completed && !pair.slave.rejectInterrogation(pending));
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testTransactions();
    testInterrogation(false);
    testInterrogation(true);
    testDirect();
    testSelection();
    testInterruptedSelect();
    testAsyncTimeouts();
}
