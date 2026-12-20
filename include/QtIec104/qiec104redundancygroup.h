// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104serversession.h"
#include <QtCore/QPointer>
#include <QtCore/QQueue>

// Server-owned group. Publish shared monitoring events here. Direct replies
// belong to the requesting session and are never replayed on another socket.
class QIec104RedundancyGroup : public QObject
{
    Q_OBJECT
public:
    QString name() const { return _name; }
    QIec104ServerSession *activeSession() const;
    qsizetype pendingCount() const { return _events.size(); }
    // False for invalid events or a full queue. Includes events awaiting N(R).
    bool enqueue(const QIecAsdu &event);

signals:
    void activeSessionChanged(QIec104ServerSession *session);
    void queueSpaceAvailable();

private:
    friend class QIec104Server;
    explicit QIec104RedundancyGroup(const QString &name, int capacity, QObject *parent);
    void attach(QIec104ServerSession *session);
    void pump();

    QString _name;
    int _capacity;
    QQueue<QByteArray> _events;
    qsizetype _inFlight = 0;
    QPointer<QIec104ServerSession> _owner;
    bool _pumping = false;
};
