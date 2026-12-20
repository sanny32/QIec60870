// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"
#include <QtCore/QDeadlineTimer>
#include <QtCore/QHash>
#include <QtCore/QObject>

// Per-session control policy. No address is enabled implicitly.
class QIecCommandHandler : public QObject
{
    Q_OBJECT
public:
    enum class Mode { Disabled, Direct, SelectBeforeOperate };
    bool configure(quint32 address, QIecTypeId type, Mode mode);
    bool setTimeouts(int selectionMs, int executionMs);

    // Reject before execution or confirm acceptance, then complete after execution.
    bool confirm(quint64 id, bool accepted);
    bool complete(quint64 id);

signals:
    void commandRequested(quint64 id, QIecAsdu command);
    void selectionExpired(quint32 address);
    void commandExpired(quint64 id);
    void commandAborted(quint64 id);

private:
    friend class QIecSlaveApplication;
    explicit QIecCommandHandler(QIecApplicationParameters parameters, QObject *parent);
    void receive(const QIecAsdu &a);
    void reset();
    void expire(quint32 address, quint64 id);
    Q_SIGNAL void replyReady(QIecAsdu asdu);

    struct Policy { QIecTypeId type; Mode mode; };
    struct Operation {
        quint64 id;
        QIecAsdu request;
        QDeadlineTimer deadline;
        bool selected;
        bool confirmed = false;
    };
    QIecApplicationParameters m_parameters;
    QHash<quint32, Policy> m_policy;
    QHash<quint32, Operation> m_operations;
    quint64 m_nextId = 0;
    int m_selectionMs = 10000;
    int m_executionMs = 30000;
};
