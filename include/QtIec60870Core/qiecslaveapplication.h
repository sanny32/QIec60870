// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecasduvalidator.h"
#include "qieccommandhandler.h"
#include "qiecendpoint.h"
#include <QtCore/QPointer>

// One instance per station and connection. The application supplies the data
// for the requested group. Incoming test commands never reach the actuator.
class QIecSlaveApplication : public QObject
{
    Q_OBJECT
public:
    explicit QIecSlaveApplication(QIecEndpoint &endpoint, quint16 station,
                                  QIecAsduValidator validator = {}, QObject *parent = nullptr);
    QIecCommandHandler *commands() { return &m_commands; }
    // Only typeId and objects are taken from the supplied batches.
    bool respondToInterrogation(quint64 id, const QList<QIecAsdu> &batches);
    bool rejectInterrogation(quint64 id);
    void setInterrogationTimeout(int ms) { if (ms > 0) m_timeoutMs = ms; }

signals:
    void interrogationRequested(quint64 id, quint8 group, quint8 originator);
    void interrogationCancelled(quint64 id);
    void unhandledAsdu(QIecAsdu asdu);

private:
    void receive(QIecAsdu request);
    void send(const QIecAsdu &reply);
    void closed();

    QPointer<QIecEndpoint> m_endpoint;
    quint16 m_station;
    QIecAsduValidator m_validator;
    QIecCommandHandler m_commands;
    quint64 m_nextId = 0;
    quint64 m_active = 0;
    bool m_sending = false;
    QIecAsdu m_interrogation;
    int m_timeoutMs = 10000;
};
