// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "proceduretest_p.h"

namespace {
using Freeze = QIecCounterInterrogationCommand::Freeze;

QIecAsdu batch(QIecTypeId type, const QIecInformationObject::Payload &payload, int count = 1)
{
    QIecAsdu result;
    result.typeId = type;
    for (int i = 0; i < count; ++i)
        result.objects.append({quint32(i + 1), payload, {}});
    return result;
}

void testCounters(bool serial)
{
    QIecAsduValidator v;
    v.profile = serial ? QIecAsduValidator::Profile::Iec101 : QIecAsduValidator::Profile::Iec104;
    if (serial)
        v.parameters = {1, 1, 2, 24};
    Pair pair(v);
    auto &slave = pair.slave;
    auto &master = pair.master;
    const quint8 oa = serial ? 0 : 7;
    quint8 group = 0;
    int seen = 0;
    QObject::connect(&slave, &Slave::counterInterrogationRequested,
                     [&](quint64 id, quint8 requested, quint8 originator) {
        CHECK(group == requested && oa == originator);
        if (group == 3) {
            CHECK(!slave.respondToInterrogation(id, {batch(T::M_SP_NA_1, QIecSinglePoint{})}));
            return;
        }
        CHECK(slave.respondToInterrogation(id, {batch(T::M_IT_NA_1, QIecIntegratedTotal{-25, 3}, 55)}));
    });
    QObject::connect(master.transactions(), &Manager::dataReceived, [&](auto tx, const QIecAsdu &a) {
        CHECK(tx->state() == State::AwaitingTermination && a.cause.code == 37 + group);
        CHECK(a.cause.originatorAddress == oa && a.commonAddress == 42);
        for (const auto &obj : a.objects) {
            CHECK(obj.address == quint32(++seen));
            CHECK(std::get<QIecIntegratedTotal>(obj.payload).value == -25);
        }
    });
    for (quint8 request : {1, 2, 4, 5}) {
        seen = 0;
        group = request == 5 ? 0 : request;
        const auto tx = master.interrogateCounters(42, {request, Freeze::Read}, oa);
        CHECK(tx && tx->state() == State::Completed && seen == 55 && tx->objectCount() == 55);
        CHECK(tx->lastResponse()->cause.code == C::ActivationTermination);
    }
    group = 3;
    CHECK(master.interrogateCounters(42, {3}, oa)->state() == State::Rejected);
    CHECK(!master.interrogateCounters(42, {6}, oa));
    int calls = 0;
    QObject::connect(&slave, &Slave::serviceRequested, [&](quint64 id, const QIecAsdu &a) {
        CHECK(a.typeId == T::C_CI_NA_1);
        const auto cmd = std::get<QIecCounterInterrogationCommand>(a.objects.first().payload);
        CHECK(cmd.request == 5 && int(cmd.freeze) == ++calls);
        CHECK(slave.confirmService(id, cmd.freeze != Freeze::Reset));
    });
    for (auto action : {Freeze::FreezeWithoutReset, Freeze::FreezeWithReset, Freeze::Reset}) {
        const auto tx = master.interrogateCounters(42, {5, action}, oa);
        CHECK(tx && tx->state() == (action == Freeze::Reset ? State::Rejected : State::Completed));
        CHECK(tx->lastResponse()->cause.code == C::ActivationConfirmation && !tx->objectCount());
    }
    CHECK(calls == 3);
}

void testRead()
{
    Pair pair;
    CHECK(pair.master.read(42, 4)->state() == State::Rejected);
    QHash<quint32, quint64> ids;
    QObject::connect(&pair.slave, &Slave::serviceRequested, [&](quint64 id, const QIecAsdu &a) {
        CHECK(a.typeId == T::C_RD_NA_1);
        ids.insert(a.objects.first().address, id);
    });
    auto first = pair.master.read(42, 100, 8);
    auto second = pair.master.read(42, 101, 9);
    CHECK(first && second && first->state() == State::AwaitingData);
    CHECK(!pair.slave.confirmService(ids[100], true));
    CHECK(!pair.slave.respondToRead(ids[100], T::M_SP_NA_1, QIecDoublePoint{}));
    CHECK(!pair.slave.respondToRead(ids[100], T::M_IT_NA_1, QIecIntegratedTotal{}));
    CHECK(pair.slave.rejectService(ids[101]));
    CHECK(second->state() == State::Rejected && second->lastResponse()->cause.code == 47);
    CHECK(pair.slave.respondToRead(ids[100], T::M_ME_NC_1, QIecFloatValue{1.25f, {}}));
    CHECK(first->state() == State::Completed && first->lastResponse()->cause.originatorAddress == 8);
    CHECK(first->lastResponse()->cause.code == C::Request && first->objectCount() == 1);
    CHECK(!pair.slave.rejectService(ids[100]));
    int cancelled = 0;
    QObject::connect(&pair.slave, &Slave::serviceCancelled, [&](quint64) { ++cancelled; });
    pair.slave.setServiceTimeout(5);
    auto stale = pair.master.read(42, 99);
    tick();
    CHECK(stale->state() == State::Rejected && cancelled == 1);
    CHECK(!pair.slave.respondToRead(ids[99], T::M_SP_NA_1, QIecSinglePoint{}));
    auto pending = pair.master.read(42, 98);
    pair.server.close();
    pair.client.close();
    CHECK(cancelled == 2 && pending->state() == State::Disconnected);
    CHECK(!pair.slave.rejectService(ids[98]));
}

void testSystem(bool serial)
{
    QIecAsduValidator v;
    v.profile = serial ? QIecAsduValidator::Profile::Iec101 : QIecAsduValidator::Profile::Iec104;
    if (serial)
        v.parameters = {1, 1, 2};
    Pair pair(v);
    auto &master = pair.master;
    auto &slave = pair.slave;
    const QDateTime now(QDate(2026, 12, 31), QTime(23, 59, 59, 990), QTimeZone::utc());
    const auto tag = *QIecCP56Time2a::fromDateTime(now);
    int initialized = 0, calls = 0;
    QObject::connect(&master, &Master::initialized, [&](const QIecAsdu &a) {
        CHECK(a.cause.code == C::Initialized && a.commonAddress == 42);
        CHECK(std::get<QIecEndOfInitialization>(a.objects.first().payload).localParametersChanged);
        ++initialized;
    });
    CHECK(slave.endOfInitialization({2, true}) && initialized == 1);
    CHECK(!slave.endOfInitialization({3, false}));
    if (serial) {
        CHECK(master.test(42)->state() == State::Completed);
        CHECK(!master.timedTest(42, 1, tag));
        const auto delay = master.measureDelay(42);
        CHECK(delay && delay->state() == State::Completed && delay->estimatedDelayMs().has_value());
        CHECK(master.loadDelay(42, 20) && slave.loadedDelayMs() == 20);
        CHECK(!master.loadDelay(42, 60000) && slave.loadedDelayMs() == 20);
    } else {
        CHECK(!master.test(42) && !master.measureDelay(42) && !master.loadDelay(42, 1));
        const auto tx = master.timedTest(42, 0xabcd, tag);
        CHECK(tx && tx->state() == State::Completed);
        CHECK(std::get<QIecTimedTestCommand>(tx->lastResponse()->objects.first().payload).counter == 0xabcd);
    }
    CHECK(master.resetProcess(42)->state() == State::Rejected);
    QObject::connect(&slave, &Slave::serviceRequested, [&](quint64 id, const QIecAsdu &a) {
        ++calls;
        if (a.typeId == T::C_CS_NA_1) {
            const auto time = std::get<QIecCP56Time2a>(a.objects.first().timestamp);
            CHECK(time.toDateTime() == now.addMSecs(serial ? 20 : 0));
            CHECK(slave.confirmService(id, true));
        } else {
            CHECK(a.typeId == T::C_RP_NA_1);
            const auto q = std::get<QIecResetProcessCommand>(a.objects.first().payload).qualifier;
            CHECK(slave.confirmService(id, q == 1));
        }
    });
    const auto sync = master.synchronizeClock(42, tag);
    CHECK(sync && sync->state() == State::Completed);
    CHECK(std::get<QIecCP56Time2a>(sync->lastResponse()->objects.first().timestamp).bytes == tag.bytes);
    CHECK(master.resetProcess(42)->state() == State::Completed);
    CHECK(master.resetProcess(42, 2)->state() == State::Rejected);
    auto test = QIecServices::resetProcess(42);
    test.cause.test = true;
    CHECK(master.transactions()->start(test)->state() == State::Rejected && calls == 3);
}

void testParameters()
{
    Pair pair;
    auto &slave = pair.slave;
    auto &master = pair.master;
    int calls = 0;
    QObject::connect(&slave, &Slave::serviceRequested, [&](quint64 id, const QIecAsdu &a) {
        ++calls;
        CHECK(a.objects.first().address == 12);
        if (a.typeId == T::P_ME_NB_1) {
            CHECK(!slave.confirmService(id, true, QIecScaledParameter{5, 2}));
            CHECK(!slave.confirmService(id, true, QIecFloatParameter{5, 1}));
            CHECK(slave.confirmService(id, true, QIecScaledParameter{5, 0x41}));
        } else {
            CHECK(slave.confirmService(id, a.typeId != T::P_ME_NC_1));
        }
    });
    CHECK(!master.loadParameter(42, 12, QIecSingleCommand{}));
    CHECK(!master.loadParameter(42, 12, QIecScaledParameter{1, 5}));
    CHECK(master.loadParameter(42, 12, QIecNormalizedParameter{1, 2})->state() == State::Completed);
    const auto tx = master.loadParameter(42, 12, QIecScaledParameter{10, 1}, 8);
    CHECK(tx && tx->state() == State::Completed && tx->lastResponse()->cause.originatorAddress == 8);
    CHECK(std::get<QIecScaledParameter>(tx->lastResponse()->objects.first().payload).value == 5);
    CHECK(master.loadParameter(42, 12, QIecFloatParameter{9.5f, 4})->state() == State::Rejected);
    CHECK(master.activateParameter(42, 12, 3, true)->state() == State::Completed);
    const auto stop = master.activateParameter(42, 12, 3, false);
    CHECK(stop && stop->state() == State::Completed && stop->lastResponse()->cause.code == C::DeactivationConfirmation);
    CHECK(!master.activateParameter(42, 12, 1, true) && calls == 5);
}

void testMatching()
{
    Wire wire;
    Master master(wire);
    const auto tx = master.loadParameter(42, 12, QIecFloatParameter{4.0f, 1}, 5);
    CHECK(tx);
    auto reply = QIecServices::activationConfirmation(tx->request());
    auto &object = reply.objects.first();
    object.payload = QIecFloatParameter{6.5f, 2};
    emit wire.asduReceived(reply);
    CHECK(!tx->isFinished());
    object.payload = QIecFloatParameter{6.5f, 1};
    object.address++;
    emit wire.asduReceived(reply);
    CHECK(!tx->isFinished());
    object.address--;
    emit wire.asduReceived(reply);
    CHECK(tx->state() == State::Completed);

    const auto sync = master.synchronizeClock(42, *QIecCP56Time2a::fromDateTime(
        QDateTime(QDate(2026, 1, 1), QTime(0, 0), QTimeZone::utc())));
    CHECK(sync);
    auto clockReply = QIecServices::activationConfirmation(sync->request());
    clockReply.objects.first().timestamp = *QIecCP56Time2a::fromDateTime(
        QDateTime(QDate(2025, 12, 31), QTime(23, 59), QTimeZone::utc()));
    emit wire.asduReceived(clockReply);
    CHECK(sync->state() == State::Completed);
    const auto delay = master.measureDelay(42);
    CHECK(delay);
    auto measured = QIecServices::activationConfirmation(delay->request());
    measured.objects.first().payload = QIecDelayAcquisitionCommand{59999};
    emit wire.asduReceived(measured);
    CHECK(delay->state() == State::Completed && delay->estimatedDelayMs() == 0);
}

void testPublishing()
{
    Pair pair;
    auto &slave = pair.slave;
    int received = 0, cycles = 0, errors = 0;
    QObject::connect(&pair.master, &Master::monitoringReceived, [&](const QIecAsdu &a) {
        CHECK(a.commonAddress == 42);
        if (a.cause.code == C::Periodic) {
            CHECK(std::get<QIecScaledValue>(a.objects.first().payload).value == ++cycles);
        }
        received += a.objects.size();
    });
    QObject::connect(&slave, &Slave::periodicFailed, [&] { ++errors; });
    const auto points = batch(T::M_SP_NA_1, QIecSinglePoint{}, 260);
    CHECK(slave.publish({points}) && received == 260);
    CHECK(slave.publish({points}, C::BackgroundScan) && received == 520);
    CHECK(!slave.publish({batch(T::M_ME_NB_1, QIecScaledValue{}), points}, C::Periodic));
    CHECK(received == 520);
    CHECK(!slave.publish({points}, C::Activation));
    CHECK(!slave.startPeriodic(0, {}));
    CHECK(slave.startPeriodic(2, [n = 0]() mutable {
        return QList<QIecAsdu>{batch(T::M_ME_NB_1, QIecScaledValue{qint16(++n), {}})};
    }));
    for (int i = 0; i < 10 && cycles < 2; ++i)
        tick();
    slave.stopPeriodic();
    CHECK(cycles >= 2 && !errors);
    const int before = received;
    tick();
    CHECK(received == before);
    CHECK(slave.startPeriodic(2, [&] {
        slave.stopPeriodic();
        return QList<QIecAsdu>{points};
    }, C::BackgroundScan));
    tick();
    CHECK(received == before);
    CHECK(slave.startPeriodic(2, [&] {
        CHECK(slave.startPeriodic(2, [] { return QList<QIecAsdu>{}; }, C::BackgroundScan));
        return QList<QIecAsdu>{points};
    }, C::BackgroundScan));
    tick();
    CHECK(received == before);
    CHECK(slave.startPeriodic(2, [&] { return QList<QIecAsdu>{points}; }));
    tick();
    CHECK(errors > 0 && received == before);
    pair.server.close();
    const int failures = errors;
    tick();
    CHECK(errors == failures && !slave.publish({points}) && !slave.endOfInitialization());
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testCounters(true);
    testCounters(false);
    testRead();
    testSystem(true);
    testSystem(false);
    testParameters();
    testMatching();
    testPublishing();
}
