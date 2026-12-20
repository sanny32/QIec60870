// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecasdu.h"
#include <QtCore/QDeadlineTimer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QSharedPointer>

// A handle remains readable after completion, including synchronous replies.
class QIecTransaction
{
public:
    using Handle = QSharedPointer<const QIecTransaction>;
    enum class State {
        AwaitingConfirmation, Selected, AwaitingData, AwaitingTermination,
        Completed, Rejected, TimedOut, Cancelled, Disconnected
    };

    quint64 id() const { return m_id; }
    State state() const { return m_state; }
    const QIecAsdu &request() const { return m_request; }
    const std::optional<QIecAsdu> &lastResponse() const { return m_response; }
    qsizetype objectCount() const { return m_count; }
    // Half the measured application round trip after subtracting peer processing time.
    std::optional<qint64> estimatedDelayMs() const { return m_delayMs; }
    bool isFinished() const
    {
        return m_state != State::AwaitingConfirmation && m_state != State::Selected
            && m_state != State::AwaitingData
            && m_state != State::AwaitingTermination;
    }

private:
    friend class QIecTransactionManager;
    quint64 m_id = 0;
    State m_state = State::AwaitingConfirmation;
    QIecAsdu m_request;
    QIecAsdu m_current;
    std::optional<QIecAsdu> m_response;
    qsizetype m_count = 0;
    QDeadlineTimer m_deadline;
    QElapsedTimer m_elapsed;
    std::optional<qint64> m_delayMs;
    bool m_autoExecute = false;
};
Q_DECLARE_METATYPE(QIecTransaction::Handle)
