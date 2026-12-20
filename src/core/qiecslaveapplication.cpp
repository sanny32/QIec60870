// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtIec60870Core/qiecasdubuilder.h>
#include <QtIec60870Core/qiecservices.h>
#include "qiecprocedure_p.h"
#include <QtCore/QTimer>

using namespace QIecServices;

QIecSlaveApplication::QIecSlaveApplication(QIecEndpoint &endpoint, quint16 station,
                                             QIecAsduValidator validator, QObject *parent)
    : QObject(parent), m_endpoint(&endpoint), m_station(station), m_validator(validator),
      m_commands(validator.parameters, this)
{
    connect(&endpoint, &QIecEndpoint::asduReceived, this, &QIecSlaveApplication::receive);
    connect(&endpoint, &QIecEndpoint::closed, this, &QIecSlaveApplication::closed);
    connect(&endpoint, &QObject::destroyed, this, &QIecSlaveApplication::closed);
    connect(&m_commands, &QIecCommandHandler::replyReady, this, &QIecSlaveApplication::send);
}

void QIecSlaveApplication::closed()
{
    m_endpoint.clear();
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
    if (a.typeId != QIecTypeId::C_IC_NA_1 && !QIecPrivate::isCommand(a.typeId)) {
        emit unhandledAsdu(a);
        return;
    }
    if (a.cause.code != QIecCause::Activation && a.cause.code != QIecCause::Deactivation) {
        // Do not reflect replies as new requests.
        emit unhandledAsdu(a);
        return;
    }
    if (!QIecPrivate::validControl(a, m_validator)) {
        if (a.commonAddress == m_station && QIecAsduCodec{}.encode(a, p))
            send(a.cause.code == QIecCause::Activation ? activationConfirmation(a, true)
                                                       : deactivationConfirmation(a, true));
        return;
    }
    if (QIecPrivate::isCommand(a.typeId)) {
        m_commands.receive(a);
        return;
    }
    a.commonAddress = m_station;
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
    if (m_sending || m_active || !isSignalConnected(QMetaMethod::fromSignal(&QIecSlaveApplication::interrogationRequested))) {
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
    const auto qoi = std::get<QIecInterrogationCommand>(a.objects.first().payload).qualifier;
    emit interrogationRequested(id, qoi - 20, a.cause.originatorAddress);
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
    cause.code = std::get<QIecInterrogationCommand>(request.objects.first().payload).qualifier;
    auto monitor = m_validator;
    monitor.direction = QIecAsduValidator::Direction::Monitor;
    QList<QIecAsdu> frames;
    // Preflight the entire reply before sending a positive ACT_CON.
    for (const auto &batch : batches) {
        QIecAsduBuilder builder(monitor.parameters);
        builder.setCommonAddress(m_station);
        builder.setTypeId(batch.type());
        builder.setCause(cause);
        for (const auto &object : batch.objects)
            builder.addObject(object);
        const auto parts = builder.build();
        if (!parts) {
            rejectInterrogation(id);
            return false;
        }
        for (const auto &frame : *parts) {
            if (!monitor.validate(frame)) {
                rejectInterrogation(id);
                return false;
            }
            frames.append(frame);
        }
    }
    m_sending = true;
    send(activationConfirmation(request));
    for (const auto &frame : std::as_const(frames)) {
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
