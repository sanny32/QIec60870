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
    : QObject(parent), m_role(role), m_params(parameters), m_clock(std::move(clock)), m_timer(this)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &QIec104Apci::checkTimeouts);
}

qint64 QIec104Apci::now() const
{
    if (m_clock)
        return m_clock();
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool QIec104Apci::online() const
{
    return m_state != State::Disconnected && m_state != State::Connecting && m_state != State::Failed;
}

void QIec104Apci::clear()
{
    m_timer.stop();
    m_parser.reset();
    m_queue.clear();
    m_sent.clear();
    m_send = m_receive = m_pendingAck = 0;
    m_controlSince.reset();
    m_testSince.reset();
}

void QIec104Apci::disconnected()
{
    const bool active = m_state == State::Active;
    clear();
    m_state = State::Disconnected;
    if (active)
        emit dataTransferChanged(false);
}

void QIec104Apci::fail(const QString &reason)
{
    const bool active = m_state == State::Active;
    clear();
    m_state = State::Failed;
    if (active)
        emit dataTransferChanged(false);
    emit errorOccurred(reason);
}

bool QIec104Apci::beginConnect()
{
    if (m_role != Role::Client || m_state != State::Disconnected || !m_params.isValid())
        return false;
    m_state = State::Connecting;
    m_idleSince = now();
    schedule();
    return true;
}

bool QIec104Apci::connected()
{
    if (!m_params.isValid() || (m_state != State::Disconnected && m_state != State::Connecting))
        return false;
    m_state = State::Stopped;
    m_idleSince = now();
    schedule();
    return true;
}

void QIec104Apci::sendControl(Frame::Type type)
{
    emit apduReady(Frame{type}.encode());
}

bool QIec104Apci::startTransfer()
{
    if (m_role != Role::Client || m_state != State::Stopped)
        return false;
    m_state = State::Starting;
    m_controlSince = now();
    sendControl(Frame::StartAct);
    schedule();
    return true;
}

bool QIec104Apci::stopTransfer()
{
    if (m_role != Role::Client || m_state != State::Active)
        return false;
    m_state = State::Stopping;
    m_controlSince = now();
    emit dataTransferChanged(false);
    acknowledge();
    if (m_state == State::Stopping)
        sendControl(Frame::StopAct);
    schedule();
    return true;
}

bool QIec104Apci::testConnection()
{
    if (!online() || m_testSince)
        return false;
    m_testSince = now();
    sendControl(Frame::TestAct);
    schedule();
    return true;
}

bool QIec104Apci::sendPayload(QByteArrayView asdu)
{
    if (!online() || asdu.isEmpty() || asdu.size() > Frame::maxPayload
        || queued() >= m_params.maxQueuedAsdus)
        return false;
    m_queue.enqueue(QByteArray(asdu.data(), asdu.size()));
    flush();
    schedule();
    return true;
}

void QIec104Apci::flush()
{
    if (m_flushing)
        return;
    QScopedValueRollback<bool> guard(m_flushing, true);
    while (m_state == State::Active && !m_queue.isEmpty() && outstanding() < m_params.k) {
        const bool full = queued() == m_params.maxQueuedAsdus;
        const Frame frame{Frame::Information, m_send, m_receive, m_queue.dequeue()};
        m_send = nextNumber(m_send);
        m_sent.enqueue(now());
        m_pendingAck = 0; // N(R) confirms all received I frames.
        emit apduReady(frame.encode());
        if (full && online() && queued() < m_params.maxQueuedAsdus)
            emit queueSpaceAvailable();
    }
}

void QIec104Apci::acknowledge()
{
    if (!m_pendingAck)
        return;
    m_pendingAck = 0;
    const Frame frame{Frame::Supervisory, 0, m_receive};
    emit apduReady(frame.encode());
}

void QIec104Apci::receiveBytes(QByteArrayView bytes)
{
    while (online() && !bytes.isEmpty()) {
        Frame frame{};
        const auto result = m_parser.next(bytes, frame);
        if (result == QIec104Parser::Invalid) {
            fail(QStringLiteral("Invalid IEC 104 APDU"));
            return;
        }
        if (result == QIec104Parser::More)
            break;
        m_idleSince = now();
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
        if (m_state != State::Active && !(m_role == Role::Client && m_state == State::Stopping)) {
            fail(QStringLiteral("I frame outside data transfer"));
            return;
        }
        if (frame.ns != m_receive) {
            fail(QStringLiteral("Unexpected N(S)"));
            return;
        }
    }
    // Distance from the peer's next expected sequence to our next send.
    const auto remaining = (m_send + 32768 - frame.nr) & 0x7fff;
    if (remaining > outstanding()) {
        fail(QStringLiteral("Invalid N(R)"));
        return;
    }
    while (outstanding() > remaining)
        m_sent.dequeue();
    if (frame.type == Frame::Information) {
        m_receive = nextNumber(m_receive);
        if (!m_pendingAck)
            m_ackSince = now();
        ++m_pendingAck;
        emit payloadReceived(frame.payload);
    }
    flush();
    if (m_pendingAck >= m_params.w || m_state == State::Stopping)
        acknowledge();
    finishStop();
}

void QIec104Apci::finishStop()
{
    if (m_role == Role::Server && m_state == State::Stopping && m_sent.isEmpty()) {
        m_state = State::Stopped;
        sendControl(Frame::StopCon);
    }
}

void QIec104Apci::handleControl(Frame::Type type)
{
    if (type == Frame::TestAct) {
        sendControl(Frame::TestCon);
    } else if (type == Frame::TestCon && m_testSince) {
        m_testSince.reset();
    } else if (type == Frame::StartAct && m_role == Role::Server
               && (m_state == State::Stopped || m_state == State::Active)) {
        const bool changed = m_state == State::Stopped;
        m_state = State::Active;
        sendControl(Frame::StartCon);
        if (changed && m_state == State::Active)
            emit dataTransferChanged(true);
        flush();
    } else if (type == Frame::StartCon && m_state == State::Starting) {
        m_controlSince.reset();
        m_state = State::Active;
        emit dataTransferChanged(true);
        flush();
    } else if (type == Frame::StopAct && m_role == Role::Server
               && (m_state == State::Active || m_state == State::Stopped)) {
        const bool changed = m_state == State::Active;
        m_state = State::Stopping;
        if (changed)
            emit dataTransferChanged(false);
        acknowledge();
        finishStop();
    } else if (type == Frame::StopCon && m_role == Role::Client && m_state == State::Stopping
               && m_sent.isEmpty()) {
        m_controlSince.reset();
        m_state = State::Stopped;
    } else {
        fail(QStringLiteral("Unexpected IEC 104 U frame"));
    }
}

void QIec104Apci::schedule()
{
    if (m_clock || (!online() && m_state != State::Connecting))
        return;
    qint64 deadline = m_idleSince + ms(m_params.t0);
    if (online()) {
        deadline = m_testSince ? *m_testSince + ms(m_params.t1) : m_idleSince + ms(m_params.t3);
        if (m_controlSince)
            deadline = qMin(deadline, *m_controlSince + ms(m_params.t1));
        if (!m_sent.isEmpty())
            deadline = qMin(deadline, m_sent.head() + ms(m_params.t1));
        if (m_pendingAck)
            deadline = qMin(deadline, m_ackSince + ms(m_params.t2));
    }
    m_timer.start(int(qMax<qint64>(0, deadline - now())));
}

void QIec104Apci::checkTimeouts()
{
    const auto time = now();
    if (m_state == State::Connecting) {
        if (time - m_idleSince >= ms(m_params.t0))
            fail(QStringLiteral("t0: connection timed out"));
        else
            schedule();
        return;
    }
    if (!online())
        return;
    const auto expired = [&](qint64 start) { return time - start >= ms(m_params.t1); };
    if ((m_controlSince && expired(*m_controlSince)) || (m_testSince && expired(*m_testSince))
        || (!m_sent.isEmpty() && expired(m_sent.head()))) {
        fail(QStringLiteral("t1: confirmation timed out"));
        return;
    }
    if (m_pendingAck && time - m_ackSince >= ms(m_params.t2))
        acknowledge();
    if (!m_testSince && time - m_idleSince >= ms(m_params.t3))
        testConnection();
    schedule();
}
