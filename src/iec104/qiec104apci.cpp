// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "qiec104apci_p.h"
#include <QtCore/QScopedValueRollback>
#include <utility>

namespace {
qint64 ms(std::chrono::seconds value)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(value).count();
}

quint16 nextNumber(quint16 n)
{
    return (n + 1) & 0x7fff;
}
}

QIec104Apci::QIec104Apci(Role role, QIec104ConnectionParameters parameters, QObject *parent, Clock clock)
    : QObject(parent), _role(role), _params(parameters), _clock(std::move(clock)), _timer(this)
{
    _timer.setSingleShot(true);
    _timer.setTimerType(Qt::PreciseTimer);
    connect(&_timer, &QTimer::timeout, this, &QIec104Apci::checkTimeouts);
}

qint64 QIec104Apci::now() const
{
    if (_clock)
        return _clock();
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool QIec104Apci::online() const
{
    return _state != State::Disconnected && _state != State::Connecting && _state != State::Failed;
}

void QIec104Apci::clear()
{
    _timer.stop();
    _parser.reset();
    _queue.clear();
    _sent.clear();
    _send = _receive = _pendingAck = 0;
    _controlSince.reset();
    _testSince.reset();
}

void QIec104Apci::disconnected()
{
    const bool active = _state == State::Active;
    clear();
    _state = State::Disconnected;
    if (active)
        emit dataTransferChanged(false);
}

void QIec104Apci::fail(const QString &reason)
{
    const bool active = _state == State::Active;
    clear();
    _state = State::Failed;
    if (active)
        emit dataTransferChanged(false);
    emit errorOccurred(reason);
}

bool QIec104Apci::beginConnect()
{
    if (_role != Role::Client || _state != State::Disconnected || !_params.isValid())
        return false;
    _state = State::Connecting;
    _idleSince = now();
    schedule();
    return true;
}

bool QIec104Apci::connected()
{
    if (!_params.isValid() || (_state != State::Disconnected && _state != State::Connecting))
        return false;
    _state = State::Stopped;
    _idleSince = now();
    schedule();
    return true;
}

void QIec104Apci::sendControl(Frame::Type type)
{
    emit apduReady(Frame{type}.encode());
}

bool QIec104Apci::startTransfer()
{
    if (_role != Role::Client || _state != State::Stopped)
        return false;
    _state = State::Starting;
    _controlSince = now();
    sendControl(Frame::StartAct);
    schedule();
    return true;
}

bool QIec104Apci::stopTransfer()
{
    if (_role != Role::Client || _state != State::Active)
        return false;
    _state = State::Stopping;
    _controlSince = now();
    emit dataTransferChanged(false);
    acknowledge();
    if (_state == State::Stopping)
        sendControl(Frame::StopAct);
    schedule();
    return true;
}

bool QIec104Apci::testConnection()
{
    if (!online() || _testSince)
        return false;
    _testSince = now();
    sendControl(Frame::TestAct);
    schedule();
    return true;
}

bool QIec104Apci::sendPayload(QByteArrayView asdu)
{
    if (!online() || asdu.isEmpty() || asdu.size() > Frame::maxPayload
        || queued() >= _params.maxQueuedAsdus)
        return false;
    _queue.enqueue(QByteArray(asdu.data(), asdu.size()));
    flush();
    schedule();
    return true;
}

void QIec104Apci::transmit(const QByteArray &asdu, bool group)
{
    const Frame frame{Frame::Information, _send, _receive, asdu};
    _send = nextNumber(_send);
    _sent.enqueue({now(), group});
    _pendingAck = 0; // N(R) confirms all received I frames.
    emit apduReady(frame.encode());
}

bool QIec104Apci::sendGroupEvent(const QByteArray &asdu)
{
    if (_state != State::Active || !_queue.isEmpty() || outstanding() >= _params.k)
        return false;
    transmit(asdu, true);
    schedule();
    return true;
}

void QIec104Apci::flush()
{
    if (_flushing)
        return;
    QScopedValueRollback<bool> guard(_flushing, true);
    while (_state == State::Active && !_queue.isEmpty() && outstanding() < _params.k) {
        const bool full = queued() == _params.maxQueuedAsdus;
        transmit(_queue.dequeue(), false);
        if (full && online() && queued() < _params.maxQueuedAsdus)
            emit queueSpaceAvailable();
    }
}

void QIec104Apci::acknowledge()
{
    if (!_pendingAck)
        return;
    _pendingAck = 0;
    const Frame frame{Frame::Supervisory, 0, _receive};
    emit apduReady(frame.encode());
}

void QIec104Apci::receiveBytes(QByteArrayView bytes)
{
    while (online() && !bytes.isEmpty()) {
        Frame frame{};
        QByteArray wire;
        const auto result = _parser.next(bytes, frame, &wire);
        if (result == QIec104Parser::Invalid) {
            fail(QStringLiteral("Invalid IEC 104 APDU"));
            return;
        }
        if (result == QIec104Parser::More)
            break;
        _idleSince = now();
        emit frameReceived(wire);
        if (online())
            handle(frame);
    }
    schedule();
}

void QIec104Apci::handle(const Frame &frame)
{
    if (frame.type != Frame::Information && frame.type != Frame::Supervisory) {
        handleControl(frame.type);
        return;
    }
    // A client may still receive data in flight until STOPDT con.
    if (frame.type == Frame::Information) {
        if (_state != State::Active && !(_role == Role::Client && _state == State::Stopping)) {
            fail(QStringLiteral("I frame outside data transfer"));
            return;
        }
        if (frame.ns != _receive) {
            fail(QStringLiteral("Unexpected N(S)"));
            return;
        }
    }
    // Distance from the peer's next expected sequence to our next send.
    const auto remaining = (_send + 32768 - frame.nr) & 0x7fff;
    if (remaining > outstanding()) {
        fail(QStringLiteral("Invalid N(R)"));
        return;
    }
    const bool advanced = outstanding() > remaining;
    int groupCount = 0;
    while (outstanding() > remaining) {
        if (_sent.dequeue().group)
            ++groupCount;
    }
    if (groupCount)
        emit groupAcknowledged(groupCount);
    if (!online())
        return;
    if (frame.type == Frame::Information) {
        _receive = nextNumber(_receive);
        if (!_pendingAck)
            _ackSince = now();
        ++_pendingAck;
        emit payloadReceived(frame.payload);
    }
    flush();
    if (advanced && _state == State::Active && outstanding() < _params.k)
        emit windowAvailable();
    if (_pendingAck >= _params.w || _state == State::Stopping)
        acknowledge();
    finishStop();
}

void QIec104Apci::finishStop()
{
    if (_role == Role::Server && _state == State::Stopping && _sent.isEmpty()) {
        _state = State::Stopped;
        sendControl(Frame::StopCon);
    }
}

void QIec104Apci::handleControl(Frame::Type type)
{
    if (type == Frame::TestAct) {
        sendControl(Frame::TestCon);
    } else if (type == Frame::TestCon && _testSince) {
        _testSince.reset();
    } else if (type == Frame::StartAct && _role == Role::Server
               && (_state == State::Stopped || _state == State::Active)) {
        const bool changed = _state == State::Stopped;
        _state = State::Active;
        sendControl(Frame::StartCon);
        if (changed && _state == State::Active)
            emit dataTransferChanged(true);
        flush();
    } else if (type == Frame::StartCon && _state == State::Starting) {
        _controlSince.reset();
        _state = State::Active;
        emit dataTransferChanged(true);
        flush();
    } else if (type == Frame::StopAct && _role == Role::Server
               && (_state == State::Active || _state == State::Stopped)) {
        const bool changed = _state == State::Active;
        _state = State::Stopping;
        if (changed)
            emit dataTransferChanged(false);
        acknowledge();
        finishStop();
    } else if (type == Frame::StopCon && _role == Role::Client && _state == State::Stopping
               && _sent.isEmpty()) {
        _controlSince.reset();
        _state = State::Stopped;
        emit stopConfirmed();
    } else {
        fail(QStringLiteral("Unexpected IEC 104 U frame"));
    }
}

void QIec104Apci::schedule()
{
    if (_clock || (!online() && _state != State::Connecting))
        return;
    qint64 deadline = _idleSince + ms(_params.t0);
    if (online()) {
        deadline = _testSince ? *_testSince + ms(_params.t1) : _idleSince + ms(_params.t3);
        if (_controlSince)
            deadline = qMin(deadline, *_controlSince + ms(_params.t1));
        if (!_sent.isEmpty())
            deadline = qMin(deadline, _sent.head().time + ms(_params.t1));
        if (_pendingAck)
            deadline = qMin(deadline, _ackSince + ms(_params.t2));
    }
    _timer.start(int(qMax<qint64>(0, deadline - now())));
}

void QIec104Apci::checkTimeouts()
{
    const auto time = now();
    if (_state == State::Connecting) {
        if (time - _idleSince >= ms(_params.t0))
            fail(QStringLiteral("t0: connection timed out"));
        else
            schedule();
        return;
    }
    if (!online())
        return;
    const auto expired = [&](qint64 start) { return time - start >= ms(_params.t1); };
    if ((_controlSince && expired(*_controlSince)) || (_testSince && expired(*_testSince))
        || (!_sent.isEmpty() && expired(_sent.head().time))) {
        fail(QStringLiteral("t1: confirmation timed out"));
        return;
    }
    if (_pendingAck && time - _ackSince >= ms(_params.t2))
        acknowledge();
    if (!_testSince && time - _idleSince >= ms(_params.t3))
        testConnection();
    schedule();
}
