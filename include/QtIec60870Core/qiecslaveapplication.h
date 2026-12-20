// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecasduvalidator.h"
#include "qieccommandhandler.h"
#include "qiecendpoint.h"
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QSharedPointer>
#include <functional>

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

    // Respond to serviceRequested once. Reads use respondToRead or rejectService.
    // For P_ME, actual may contain the parameter in effect after processing.
    bool respondToRead(quint64 id, QIecTypeId type, const QIecInformationObject::Payload &value,
                       const QIecInformationObject::Timestamp &timestamp = {});
    bool confirmService(quint64 id, bool accepted,
                        std::optional<QIecInformationObject::Payload> actual = {});
    bool rejectService(quint64 id);
    void setServiceTimeout(int ms) { if (ms > 0) m_serviceTimeoutMs = ms; }
    quint16 loadedDelayMs() const { return m_delayMs; }

    bool endOfInitialization(QIecEndOfInitialization info = {});
    bool publish(const QList<QIecAsdu> &batches, QIecCause cause = QIecCause::Spontaneous);
    using DataProvider = std::function<QList<QIecAsdu>()>;
    bool startPeriodic(int intervalMs, DataProvider provider, QIecCause cause = QIecCause::Periodic);
    void stopPeriodic();

signals:
    // Read-only counter requests use respondToInterrogation / rejectInterrogation.
    void counterInterrogationRequested(quint64 id, quint8 group, quint8 originator);
    // Read, freeze/reset, clock sync, process reset, parameter load and activation.
    // The clock request includes the loaded delay. The wire confirmation echoes the original.
    void serviceRequested(quint64 id, QIecAsdu request);
    void serviceCancelled(quint64 id);
    void delayLoaded(quint16 milliseconds);
    void periodicFailed();
    void interrogationRequested(quint64 id, quint8 group, quint8 originator);
    void interrogationCancelled(quint64 id);
    void unhandledAsdu(QIecAsdu asdu);

private:
    void receive(QIecAsdu request);
    void send(const QIecAsdu &reply);
    void closed();
    void receiveService(QIecAsdu request);
    void receiveInterrogation(const QIecAsdu &request);
    bool validMonitor(const QIecAsdu &asdu) const;
    std::optional<QList<QIecAsdu>> buildFrames(const QList<QIecAsdu> &batches,
                                              QIecCauseOfTransmission cause) const;

    QPointer<QIecEndpoint> m_endpoint;
    quint16 m_station;
    QIecAsduValidator m_validator;
    QIecCommandHandler m_commands;
    quint64 m_nextId = 0;
    quint64 m_active = 0;
    bool m_sending = false;
    QIecAsdu m_interrogation;
    int m_timeoutMs = 10000;
    int m_serviceTimeoutMs = 10000;
    QHash<quint64, QIecAsdu> m_services;
    quint16 m_delayMs = 0;
    QTimer m_periodic;
    QSharedPointer<DataProvider> m_provider;
    QIecCause m_periodicCause = QIecCause::Periodic;
};
