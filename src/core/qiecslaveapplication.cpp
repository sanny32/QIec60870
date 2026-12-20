// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtIec60870Core/qiecasdubuilder.h>
#include <QtIec60870Core/qiecservices.h>
#include "qiecprocedure_p.h"
#include <QtCore/QTimer>
#include <QtCore/QDeadlineTimer>
#include <utility>

using namespace QIecServices;
using T = QIecTypeId;
using C = QIecCause;

QIecSlaveApplication::QIecSlaveApplication(QIecEndpoint &endpoint, quint16 station,
                                             QIecAsduValidator validator, QObject *parent)
    : QObject(parent), m_endpoint(&endpoint), m_station(station), m_validator(validator),
      m_commands(validator.parameters, this), m_periodic(this)
{
    connect(&m_periodic, &QTimer::timeout, this, [this] {
        const auto provider = m_provider;
        if (!provider)
            return;
        const auto batches = (*provider)();
        if (provider == m_provider && !batches.isEmpty() && !publish(batches, m_periodicCause))
            emit periodicFailed();
    });
    connect(&endpoint, &QIecEndpoint::asduReceived, this, &QIecSlaveApplication::receive);
    connect(&endpoint, &QIecEndpoint::closed, this, &QIecSlaveApplication::closed);
    connect(&endpoint, &QObject::destroyed, this, &QIecSlaveApplication::closed);
    connect(&m_commands, &QIecCommandHandler::replyReady, this, &QIecSlaveApplication::send);
}

void QIecSlaveApplication::closed()
{
    m_endpoint.clear();
    stopPeriodic();
    const auto ids = m_services.keys();
    m_services.clear();
    for (auto id : ids)
        emit serviceCancelled(id);
    m_commands.reset();
    if (m_active) {
        const auto id = m_active;
        m_active = 0;
        emit interrogationCancelled(id);
    }
}

void QIecSlaveApplication::send(const QIecAsdu &a)
{
    if (m_endpoint)
        m_endpoint->sendAsdu(a);
}

void QIecSlaveApplication::receive(QIecAsdu a)
{
    const auto &p = m_validator.parameters;
    const auto global = p.commonAddressSize == 1 ? 255 : 65535;
    if (!m_endpoint || !m_station || m_station >= global
        || (a.commonAddress != m_station && a.commonAddress != global))
        return;
    const bool system = a.typeId >= T::C_IC_NA_1 && a.typeId <= T::C_TS_TA_1;
    const bool parameter = a.typeId >= T::P_ME_NA_1 && a.typeId <= T::P_AC_NA_1;
    if (!system && !parameter && !QIecPrivate::isCommand(a.typeId)) {
        emit unhandledAsdu(a);
        return;
    }
    if (a.cause.code != C::Activation && a.cause.code != C::Deactivation
        && !(a.typeId == T::C_RD_NA_1 && a.cause.code == C::Request)
        && !(a.typeId == T::C_CD_NA_1 && a.cause.code == C::Spontaneous)) {
        // Do not reflect replies as new requests.
        emit unhandledAsdu(a);
        return;
    }
    if (!QIecPrivate::validControl(a, m_validator)) {
        if (a.commonAddress == m_station && QIecAsduCodec{}.encode(a, p)) {
            if (a.cause.code == C::Activation)
                send(activationConfirmation(a, true));
            else if (a.cause.code == C::Deactivation)
                send(deactivationConfirmation(a, true));
            else
                send(unknownCause(a));
        }
        return;
    }
    if (QIecPrivate::isCommand(a.typeId)) {
        m_commands.receive(a);
        return;
    }
    a.commonAddress = m_station;
    if (a.typeId == T::C_IC_NA_1 || QIecPrivate::readsCounters(a))
        receiveInterrogation(a);
    else
        receiveService(a);
}

void QIecSlaveApplication::receiveInterrogation(const QIecAsdu &a)
{
    const auto &p = m_validator.parameters;
    if (a.cause.code == QIecCause::Deactivation) {
        const auto id = m_active;
        const bool matches = id && QIecPrivate::echoes(m_interrogation, a, p);
        if (matches)
            m_active = 0;
        send(deactivationConfirmation(a, !matches));
        if (matches)
            emit interrogationCancelled(id);
        return;
    }
    const bool counters = a.typeId == T::C_CI_NA_1;
    const auto signal = counters ? &QIecSlaveApplication::counterInterrogationRequested
                                 : &QIecSlaveApplication::interrogationRequested;
    if (m_sending || m_active || !isSignalConnected(QMetaMethod::fromSignal(signal))) {
        send(activationConfirmation(a, true));
        return;
    }
    const auto id = ++m_nextId;
    m_active = id;
    m_interrogation = a;
    QTimer::singleShot(m_timeoutMs, Qt::PreciseTimer, this, [this, id] {
        if (rejectInterrogation(id))
            emit interrogationCancelled(id);
    });
    const auto &payload = a.objects.first().payload;
    if (counters) {
        const auto group = std::get<QIecCounterInterrogationCommand>(payload).request;
        emit counterInterrogationRequested(id, group == 5 ? 0 : group, a.cause.originatorAddress);
    } else {
        const auto qoi = std::get<QIecInterrogationCommand>(payload).qualifier;
        emit interrogationRequested(id, qoi - 20, a.cause.originatorAddress);
    }
}

bool QIecSlaveApplication::rejectInterrogation(quint64 id)
{
    if (!id || id != m_active || m_sending)
        return false;
    m_active = 0;
    send(activationConfirmation(m_interrogation, true));
    return true;
}

bool QIecSlaveApplication::respondToInterrogation(quint64 id, const QList<QIecAsdu> &batches)
{
    if (!id || id != m_active || m_sending)
        return false;
    const auto request = m_interrogation;
    auto cause = request.cause;
    const auto &payload = request.objects.first().payload;
    if (request.typeId == T::C_CI_NA_1) {
        const auto group = std::get<QIecCounterInterrogationCommand>(payload).request;
        cause.code = group == 5 ? C::CounterGeneral : C::CounterGeneral + group;
    } else {
        cause.code = std::get<QIecInterrogationCommand>(payload).qualifier;
    }
    const auto frames = buildFrames(batches, cause);
    if (!frames) {
        rejectInterrogation(id);
        return false;
    }
    m_sending = true;
    send(activationConfirmation(request));
    for (const auto &frame : *frames) {
        if (m_active != id)
            break;
        send(frame);
    }
    m_sending = false;
    if (m_active != id)
        return false;
    m_active = 0;
    send(activationTermination(request));
    return true;
}

std::optional<QList<QIecAsdu>> QIecSlaveApplication::buildFrames(
    const QList<QIecAsdu> &batches, QIecCauseOfTransmission cause) const
{
    auto monitor = m_validator;
    monitor.direction = QIecAsduValidator::Direction::Monitor;
    QList<QIecAsdu> frames;
    for (const auto &batch : batches) {
        QIecAsduBuilder builder(monitor.parameters);
        builder.setCommonAddress(m_station);
        builder.setTypeId(batch.type());
        builder.setCause(cause);
        for (const auto &object : batch.objects)
            builder.addObject(object);
        const auto parts = builder.build();
        if (!parts)
            return std::nullopt;
        for (const auto &frame : *parts) {
            if (!monitor.validate(frame))
                return std::nullopt;
            frames.append(frame);
        }
    }
    return frames;
}

bool QIecSlaveApplication::validMonitor(const QIecAsdu &a) const
{
    auto validator = m_validator;
    validator.direction = QIecAsduValidator::Direction::Monitor;
    return validator.validate(a);
}

void QIecSlaveApplication::receiveService(QIecAsdu a)
{
    if (a.typeId == T::C_TS_NA_1 || a.typeId == T::C_TS_TA_1) {
        send(activationConfirmation(a));
        return;
    }
    if (a.typeId == T::C_CD_NA_1) {
        auto &delay = std::get<QIecDelayAcquisitionCommand>(a.objects.first().payload);
        if (a.cause.code == C::Spontaneous) {
            if (!a.cause.test) {
                m_delayMs = delay.milliseconds;
                emit delayLoaded(m_delayMs);
            }
        } else {
            // Immediate reply, no simulated transport or application processing delay.
            delay.milliseconds = 0;
            send(activationConfirmation(a));
        }
        return;
    }

    const bool read = a.typeId == T::C_RD_NA_1;
    const auto reject = [this, &a, read] {
        if (read)
            send(unknownInformationObjectAddress(a));
        else if (a.cause.code == C::Deactivation)
            send(deactivationConfirmation(a, true));
        else
            send(activationConfirmation(a, true));
    };

    // Do not dispatch test-mode writes to live application handlers.
    if ((!read && a.cause.test)
        || !isSignalConnected(QMetaMethod::fromSignal(&QIecSlaveApplication::serviceRequested))) {
        reject();
        return;
    }
    for (const auto &pending : std::as_const(m_services)) {
        if (pending.typeId == a.typeId && pending.objects.first().address == a.objects.first().address
            && (!read || pending.cause.originatorAddress == a.cause.originatorAddress)) {
            reject();
            return;
        }
    }

    const auto original = a;
    if (a.typeId == T::C_CS_NA_1 && m_delayMs) {
        auto &time = std::get<QIecCP56Time2a>(a.objects.first().timestamp);
        const auto zone = m_validator.referenceTime.isValid() ? m_validator.referenceTime.timeZone()
                                                              : QTimeZone::utc();
        const auto corrected = QIecCP56Time2a::fromDateTime(time.toDateTime(zone).addMSecs(m_delayMs));
        if (!corrected) {
            reject();
            return;
        }
        time = *corrected;
    }
    const auto id = ++m_nextId;
    const QDeadlineTimer deadline(m_serviceTimeoutMs, Qt::PreciseTimer);
    m_services.insert(id, original);
    emit serviceRequested(id, a);
    // Synchronous handlers have already removed the request.
    if (m_services.contains(id)) {
        QTimer::singleShot(int(deadline.remainingTime()), Qt::PreciseTimer, this, [this, id] {
            if (rejectService(id))
                emit serviceCancelled(id);
        });
    }
}

bool QIecSlaveApplication::respondToRead(quint64 id, QIecTypeId type,
                                          const QIecInformationObject::Payload &value,
                                          const QIecInformationObject::Timestamp &timestamp)
{
    const auto it = m_services.constFind(id);
    if (it == m_services.cend() || it->typeId != T::C_RD_NA_1 || type > T::M_EP_TF_1)
        return false;
    QIecAsdu reply{type, it->cause, m_station, false, {{it->objects.first().address, value, timestamp}}};
    if (!validMonitor(reply))
        return false;
    m_services.remove(id);
    send(reply);
    return true;
}

bool QIecSlaveApplication::confirmService(quint64 id, bool accepted,
                                          std::optional<QIecInformationObject::Payload> actual)
{
    const auto it = m_services.constFind(id);
    if (it == m_services.cend() || it->typeId == T::C_RD_NA_1)
        return false;
    auto reply = it->cause.code == C::Deactivation ? deactivationConfirmation(*it, !accepted)
                                                   : activationConfirmation(*it, !accepted);
    if (actual) {
        auto &payload = reply.objects.first().payload;
        if (reply.typeId < T::P_ME_NA_1 || reply.typeId > T::P_ME_NC_1
            || QIecPrivate::parameterKind(payload) != QIecPrivate::parameterKind(*actual))
            return false;
        payload = *actual;
    }
    if (!validMonitor(reply))
        return false;
    m_services.remove(id);
    send(reply);
    return true;
}

bool QIecSlaveApplication::rejectService(quint64 id)
{
    const auto it = m_services.constFind(id);
    if (it == m_services.cend())
        return false;
    if (it->typeId != T::C_RD_NA_1)
        return confirmService(id, false);
    const auto reply = unknownInformationObjectAddress(*it);
    m_services.remove(id);
    send(reply);
    return true;
}

bool QIecSlaveApplication::endOfInitialization(QIecEndOfInitialization info)
{
    const auto a = QIecServices::endOfInitialization(m_station, info);
    if (!m_endpoint || !validMonitor(a))
        return false;
    send(a);
    return true;
}

bool QIecSlaveApplication::publish(const QList<QIecAsdu> &batches, QIecCause cause)
{
    if (!m_endpoint || batches.isEmpty()
        || (cause != C::Spontaneous && cause != C::Periodic && cause != C::BackgroundScan
            && cause != C::ReturnRemote && cause != C::ReturnLocal))
        return false;
    for (const auto &batch : batches) {
        if (batch.typeId > T::M_EP_TF_1 && batch.typeId != T::C_CS_NA_1)
            return false;
    }
    const auto frames = buildFrames(batches, {cause});
    if (!frames)
        return false;
    for (const auto &frame : *frames) {
        if (!m_endpoint)
            return false;
        send(frame);
    }
    return true;
}

bool QIecSlaveApplication::startPeriodic(int intervalMs, DataProvider provider, QIecCause cause)
{
    if (!m_endpoint || !provider || intervalMs <= 0 || (cause != C::Periodic && cause != C::BackgroundScan))
        return false;
    m_provider = QSharedPointer<DataProvider>::create(std::move(provider));
    m_periodicCause = cause;
    m_periodic.start(intervalMs);
    return true;
}

void QIecSlaveApplication::stopPeriodic()
{
    m_periodic.stop();
    m_provider.clear();
}
