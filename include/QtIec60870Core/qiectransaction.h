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

    quint64 id() const { return _id; }
    State state() const { return _state; }
    const QIecAsdu &request() const { return _request; }
    const std::optional<QIecAsdu> &lastResponse() const { return _response; }
    qsizetype objectCount() const { return _count; }
    // Half the measured application round trip after subtracting peer processing time.
    std::optional<qint64> estimatedDelayMs() const { return _delayMs; }
    bool isFinished() const
    {
        return _state != State::AwaitingConfirmation && _state != State::Selected
            && _state != State::AwaitingData
            && _state != State::AwaitingTermination;
    }

private:
    friend class QIecTransactionManager;
    quint64 _id = 0;
    State _state = State::AwaitingConfirmation;
    QIecAsdu _request;
    QIecAsdu _current;
    std::optional<QIecAsdu> _response;
    qsizetype _count = 0;
    QDeadlineTimer _deadline;
    QElapsedTimer _elapsed;
    std::optional<qint64> _delayMs;
    bool _autoExecute = false;
};
Q_DECLARE_METATYPE(QIecTransaction::Handle)
