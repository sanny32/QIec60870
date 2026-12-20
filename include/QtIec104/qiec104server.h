// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104redundancygroup.h"
#include <QtCore/QHash>
#include <QtCore/QSet>

class QTcpServer;

class QIec104Server : public QObject
{
    Q_OBJECT
public:
    explicit QIec104Server(QObject *parent = nullptr);
    // Configure before listen(). No groups means independent connections.
    // Empty peers defines the fallback group. Otherwise unknown peers are refused.
    QIec104RedundancyGroup *addRedundancyGroup(const QString &name,
                                              const QList<QHostAddress> &peers = {},
                                              int capacity = 1024);
    virtual void listen(const QHostAddress &address, quint16 port = 2404,
                        const QIec104ConnectionParameters &parameters = {});
    virtual void close();
    bool isListening() const;
    quint16 serverPort() const;
    qsizetype sessionCount() const { return _sessions.size(); }

signals:
    // Attach application handlers here, before processing the first APDU.
    void sessionOpened(QIec104ServerSession *session);
    void errorOccurred(const QString &message);

private:
    void acceptPending();
    QHash<QHostAddress, QIec104RedundancyGroup *> _groups;
    QIec104RedundancyGroup *_fallback = nullptr;
    QTcpServer *_listener;
    QIec104ConnectionParameters _parameters;
    QSet<QIec104ServerSession *> _sessions;
};
