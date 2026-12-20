// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104serversession.h"
#include <QtCore/QSet>

class QTcpServer;

class QIec104Server : public QObject
{
    Q_OBJECT
public:
    explicit QIec104Server(QObject *parent = nullptr);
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
    QTcpServer *_listener;
    QIec104ConnectionParameters _parameters;
    QSet<QIec104ServerSession *> _sessions;
};
