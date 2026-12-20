// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qieccommandhandler.h>
#include <QtIec60870Core/qiecservices.h>
#include "qiecprocedure_p.h"
#include <QtCore/QTimer>

QIecCommandHandler::QIecCommandHandler(QIecApplicationParameters parameters, QObject *parent)
    : QObject(parent), m_parameters(parameters)
{
}

bool QIecCommandHandler::configure(quint32 address, QIecTypeId type, Mode mode)
{
    if (mode == Mode::Disabled) {
        m_policy.remove(address);
        if (m_operations.contains(address)) {
            const auto op = m_operations.take(address);
            if (!op.selected) {
                if (!op.confirmed)
                    emit replyReady(QIecServices::activationConfirmation(op.request, true));
                emit commandAborted(op.id);
            }
        }
        return true;
    }
    if (!QIecPrivate::isCommand(type) || !m_parameters.isValid()
        || address >= (1u << (8 * m_parameters.informationObjectAddressSize))
        || m_operations.contains(address)
        || (mode == Mode::SelectBeforeOperate && (type == QIecTypeId::C_BO_NA_1
                                                  || type == QIecTypeId::C_BO_TA_1)))
        return false;
    m_policy.insert(address, {type, mode});
    return true;
}

bool QIecCommandHandler::setTimeouts(int selectionMs, int executionMs)
{
    if (selectionMs <= 0 || executionMs <= 0)
        return false;
    m_selectionMs = selectionMs;
    m_executionMs = executionMs;
    return true;
}

void QIecCommandHandler::expire(quint32 address, quint64 id)
{
    const auto it = m_operations.constFind(address);
    if (it == m_operations.cend() || it->id != id || !it->deadline.hasExpired())
        return;
    const auto op = m_operations.take(address);
    if (op.selected) {
        emit selectionExpired(address);
    } else {
        // Never invent successful completion after an accepted operation timed out.
        if (!op.confirmed)
            emit replyReady(QIecServices::activationConfirmation(op.request, true));
        emit commandExpired(id);
    }
}

void QIecCommandHandler::reset()
{
    const auto operations = m_operations;
    m_operations.clear();
    for (const auto &op : operations) {
        if (!op.selected)
            emit commandAborted(op.id);
    }
}

void QIecCommandHandler::receive(const QIecAsdu &a)
{
    const auto address = a.objects.first().address;
    if (m_operations.contains(address))
        expire(address, m_operations.value(address).id);
    const auto policy = m_policy.constFind(address);
    if (policy == m_policy.cend()) {
        emit replyReady(QIecServices::unknownInformationObjectAddress(a));
        return;
    }
    const bool cancel = a.cause.code == QIecCause::Deactivation;
    const bool select = QIecPrivate::isSelect(a);
    const bool sbo = policy->mode == Mode::SelectBeforeOperate;
    const auto current = m_operations.constFind(address);
    const bool busy = current != m_operations.cend();
    bool matches = false;
    if (busy && current->selected) {
        auto candidate = a;
        QIecPrivate::setSelect(candidate, true);
        // Select and execute may carry different, independently checked timestamps.
        candidate.objects.first().timestamp = current->request.objects.first().timestamp;
        matches = QIecPrivate::echoes(current->request, candidate, m_parameters);
    }
    if (cancel) {
        if (matches)
            m_operations.remove(address);
        emit replyReady(QIecServices::deactivationConfirmation(a, !matches));
        return;
    }
    if (a.cause.test || a.typeId != policy->type || (select && (!sbo || busy))
        || (!select && (sbo ? !matches : busy))) {
        emit replyReady(QIecServices::activationConfirmation(a, true));
        return;
    }

    const auto id = ++m_nextId;
    const int timeout = select ? m_selectionMs : m_executionMs;
    m_operations.insert(address, {id, a, QDeadlineTimer(timeout, Qt::PreciseTimer), select});
    QTimer::singleShot(timeout, Qt::PreciseTimer, this, [this, address, id] { expire(address, id); });
    if (select)
        emit replyReady(QIecServices::activationConfirmation(a));
    else if (isSignalConnected(QMetaMethod::fromSignal(&QIecCommandHandler::commandRequested)))
        emit commandRequested(id, a);
    else
        confirm(id, false);
}

bool QIecCommandHandler::confirm(quint64 id, bool accepted)
{
    for (auto it = m_operations.begin(); it != m_operations.end(); ++it) {
        if (it->id != id || it->selected || it->confirmed)
            continue;
        if (it->deadline.hasExpired()) {
            expire(it.key(), id);
            return false;
        }
        const auto reply = QIecServices::activationConfirmation(it->request, !accepted);
        if (accepted)
            it->confirmed = true;
        else
            m_operations.erase(it);
        emit replyReady(reply);
        return true;
    }
    return false;
}

bool QIecCommandHandler::complete(quint64 id)
{
    for (auto it = m_operations.begin(); it != m_operations.end(); ++it) {
        if (it->id != id || !it->confirmed)
            continue;
        if (it->deadline.hasExpired()) {
            expire(it.key(), id);
            return false;
        }
        const auto reply = QIecServices::activationTermination(it->request);
        m_operations.erase(it);
        emit replyReady(reply);
        return true;
    }
    return false;
}
