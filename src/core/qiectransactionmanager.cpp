// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiectransactionmanager.h>
#include "qiecprocedure_p.h"
#include <utility>

namespace {
using C = QIecCause;
using T = QIecTypeId;
using State = QIecTransaction::State;

bool sameSource(const QIecAsdu &a, const QIecAsdu &b)
{
    return a.commonAddress == b.commonAddress && a.cause.originatorAddress == b.cause.originatorAddress
        && a.cause.test == b.cause.test;
}

// Some ACT_CON responses report a measured or applied value instead of echoing it.
bool matchesReply(const QIecAsdu &request, const QIecAsdu &reply, const QIecApplicationParameters &p)
{
    if (request.typeId != reply.typeId)
        return false;
    if (reply.cause.code == C::ActivationConfirmation) {
        if (request.typeId == T::C_CD_NA_1 || request.typeId == T::C_CS_NA_1)
            return true; // Single IOA zero, source already matched.
        if (request.typeId >= T::P_ME_NA_1 && request.typeId <= T::P_ME_NC_1) {
            const auto &req = request.objects.first();
            const auto &res = reply.objects.first();
            return req.address == res.address
                && QIecPrivate::parameterKind(req.payload) == QIecPrivate::parameterKind(res.payload);
        }
    }
    return QIecPrivate::echoes(request, reply, p);
}

bool matchesData(const QIecAsdu &request, const QIecAsdu &data)
{
    if (request.typeId == T::C_RD_NA_1)
        return data.typeId <= 40 && data.cause.code == C::Request && data.objects.size() == 1
            && data.objects.first().address == request.objects.first().address;
    if (request.typeId == T::C_IC_NA_1)
        return data.cause.code == std::get<QIecInterrogationCommand>(request.objects.first().payload).qualifier;
    if (request.typeId == T::C_CI_NA_1) {
        const auto group = std::get<QIecCounterInterrogationCommand>(request.objects.first().payload).request;
        return data.cause.code == (group == 5 ? C::CounterGeneral : C::CounterGeneral + group);
    }
    return false;
}
}

QIecTransactionManager::QIecTransactionManager(QIecEndpoint &endpoint, QIecAsduValidator validator,
                                                 QObject *parent)
    : QObject(parent), _endpoint(&endpoint), _validator(validator), _timer(this)
{
    _timer.setSingleShot(true);
    _timer.setTimerType(Qt::PreciseTimer);
    connect(&_timer, &QTimer::timeout, this, &QIecTransactionManager::expire);
    connect(&endpoint, &QIecEndpoint::asduReceived, this, &QIecTransactionManager::receive);
    connect(&endpoint, &QIecEndpoint::opened, this, [this, &endpoint] { _endpoint = &endpoint; });
    connect(&endpoint, &QIecEndpoint::closed, this, &QIecTransactionManager::closed);
    connect(&endpoint, &QObject::destroyed, this, &QIecTransactionManager::closed);
}

QIecTransactionManager::~QIecTransactionManager()
{
    for (const auto &tx : std::as_const(_pending))
        tx->_state = State::Disconnected;
}

bool QIecTransactionManager::sendDelay(const QIecAsdu &a)
{
    if (!_endpoint || !QIecPrivate::validControl(a, _validator, &_error))
        return false;
    return _endpoint->trySendAsdu(a);
}

QIecTransaction::Handle QIecTransactionManager::start(const QIecAsdu &a, int timeoutMs, bool autoExecute)
{
    _error.clear();
    if (!QIecPrivate::validControl(a, _validator, &_error))
        return {};
    if (!_endpoint || timeoutMs <= 0 || QIecPrivate::broadcast(a.commonAddress, _validator.parameters)
        || (a.cause.code != C::Activation && a.cause.code != C::Deactivation
            && a.typeId != T::C_RD_NA_1)
        || (autoExecute && (a.cause.code != C::Activation || !QIecPrivate::isSelect(a)))) {
        _error = QStringLiteral("Expected an open endpoint, positive timeout and a unicast request");
        return {};
    }
    for (const auto &active : std::as_const(_pending)) {
        const auto &other = active->request();
        if (sameSource(other, a) && other.typeId == a.typeId
            && other.objects.first().address == a.objects.first().address) {
            _error = QStringLiteral("An indistinguishable request is already pending");
            return {};
        }
    }

    auto tx = Pending::create();
    tx->_id = ++_nextId;
    tx->_request = a;
    tx->_current = a;
    tx->_autoExecute = autoExecute;
    tx->_deadline = QDeadlineTimer(timeoutMs, Qt::PreciseTimer);
    if (a.typeId == T::C_RD_NA_1)
        tx->_state = State::AwaitingData;
    // Register before sending: an in-process peer can answer synchronously.
    _pending.insert(tx->id(), tx);
    schedule();
    if (a.typeId == T::C_CD_NA_1)
        tx->_elapsed.start();
    if (!_endpoint->trySendAsdu(a) && _pending.remove(tx->id())) {
        schedule();
        _error = QStringLiteral("Endpoint did not accept the request");
        return {};
    }
    return tx;
}

void QIecTransactionManager::finish(Pending tx, State state)
{
    if (!tx || !_pending.remove(tx->id()))
        return;
    tx->_state = state;
    schedule();
    emit finished(tx);
}

bool QIecTransactionManager::cancel(quint64 id)
{
    const auto tx = _pending.value(id);
    if (!tx)
        return false;
    finish(tx, State::Cancelled);
    return true;
}

void QIecTransactionManager::closed()
{
    _endpoint.clear();
    for (const auto &tx : _pending.values())
        finish(tx, State::Disconnected);
}

void QIecTransactionManager::schedule()
{
    _timer.stop();
    if (_pending.isEmpty())
        return;
    auto first = QDeadlineTimer(QDeadlineTimer::Forever);
    for (const auto &tx : std::as_const(_pending))
        first = qMin(first, tx->_deadline);
    _timer.start(int(first.remainingTime()));
}

void QIecTransactionManager::expire()
{
    for (const auto &tx : _pending.values()) {
        if (tx->_deadline.hasExpired())
            finish(tx, State::TimedOut);
    }
    schedule();
}

void QIecTransactionManager::receive(QIecAsdu a)
{
    if (!_endpoint)
        return;
    expire();
    auto monitor = _validator;
    monitor.direction = QIecAsduValidator::Direction::Monitor;
    if (!monitor.validate(a)) {
        emit unmatchedAsdu(a);
        return;
    }
    for (const auto &tx : _pending.values()) {
        const auto &request = tx->_current;
        if (!sameSource(request, a))
            continue;
        if ((tx->state() == State::AwaitingData || tx->state() == State::AwaitingTermination)
            && matchesData(request, a)) {
            tx->_count += a.objects.size();
            tx->_response = a;
            emit dataReceived(tx, a);
            if (request.typeId == T::C_RD_NA_1)
                finish(tx, State::Completed);
            return;
        }
        if (!matchesReply(request, a, monitor.parameters))
            continue;

        const auto c = a.cause.code;
        const bool deactivation = request.cause.code == C::Deactivation;
        if (c >= C::UnknownTypeId && c <= C::UnknownInformationObjectAddress) {
            tx->_response = a;
            finish(tx, State::Rejected);
            return;
        }
        if (tx->state() == State::AwaitingTermination && c == C::ActivationTermination) {
            tx->_response = a;
            finish(tx, State::Completed);
            return;
        }
        if (tx->state() != State::AwaitingConfirmation
            || c != (deactivation ? C::DeactivationConfirmation : C::ActivationConfirmation))
            continue;
        tx->_response = a;
        if (a.cause.negative) {
            finish(tx, State::Rejected);
            return;
        }
        if (request.typeId == T::C_CD_NA_1) {
            const auto peerMs = std::get<QIecDelayAcquisitionCommand>(a.objects.first().payload).milliseconds;
            tx->_delayMs = qMax<qint64>(0, tx->_elapsed.elapsed() - peerMs) / 2;
        }
        const bool execute = tx->_autoExecute;
        const bool wait = !deactivation && (request.typeId == T::C_IC_NA_1
            || QIecPrivate::readsCounters(request)
            || (QIecPrivate::isCommand(request.typeId) && !QIecPrivate::isSelect(request)));
        if (wait)
            tx->_state = State::AwaitingTermination;
        if (execute)
            tx->_state = State::Selected;
        emit confirmed(tx, a);
        if (tx->isFinished())
            return;
        if (execute) {
            tx->_autoExecute = false;
            QIecPrivate::setSelect(tx->_current, false);
            if (tx->_deadline.hasExpired()
                || !QIecPrivate::validControl(tx->_current, _validator)) {
                finish(tx, State::TimedOut);
            } else if (_endpoint) {
                tx->_state = State::AwaitingConfirmation;
                if (!_endpoint->trySendAsdu(tx->_current))
                    finish(tx, State::Cancelled);
            }
        } else if (!wait) {
            finish(tx, State::Completed);
        }
        return;
    }
    emit unmatchedAsdu(a);
}
