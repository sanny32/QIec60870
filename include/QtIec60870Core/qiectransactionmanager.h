// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecasduvalidator.h"
#include "qiecendpoint.h"
#include "qiectransaction.h"
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

// One manager per connection. Requests with indistinguishable replies cannot overlap.
class QIecTransactionManager : public QObject
{
    Q_OBJECT
public:
    explicit QIecTransactionManager(QIecEndpoint &endpoint, QIecAsduValidator validator = {},
                                    QObject *parent = nullptr);
    ~QIecTransactionManager() override;

    // Total deadline for the whole operation, including selection and execution.
    QIecTransaction::Handle start(const QIecAsdu &request, int timeoutMs = 10000,
                                   bool executeAfterSelect = false);
    // Local cancellation never sends or retries a control command.
    bool cancel(quint64 id);
    qsizetype pendingCount() const { return _pending.size(); }
    QString errorString() const { return _error; }

signals:
    void confirmed(QIecTransaction::Handle transaction, QIecAsdu response);
    void dataReceived(QIecTransaction::Handle transaction, QIecAsdu data);
    void finished(QIecTransaction::Handle transaction);
    void unmatchedAsdu(QIecAsdu asdu);

private:
    friend class QIecMasterApplication;
    bool sendDelay(const QIecAsdu &a);
    using Pending = QSharedPointer<QIecTransaction>;
    void receive(QIecAsdu asdu);
    void finish(Pending tx, QIecTransaction::State state);
    void expire();
    void schedule();
    void closed();

    QPointer<QIecEndpoint> _endpoint;
    QIecAsduValidator _validator;
    QHash<quint64, Pending> _pending;
    quint64 _nextId = 0;
    QTimer _timer;
    QString _error;
};
