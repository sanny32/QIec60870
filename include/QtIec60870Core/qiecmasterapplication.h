// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiectransactionmanager.h"

class QIecMasterApplication : public QObject
{
    Q_OBJECT
public:
    explicit QIecMasterApplication(QIecEndpoint &endpoint, QIecAsduValidator validator = {},
                                   QObject *parent = nullptr);

    QIecTransactionManager *transactions() { return &m_transactions; }
    // Group zero requests the complete station. Groups 1–16 map to QOI 21–36.
    QIecTransaction::Handle interrogate(quint16 station, quint8 group = 0,
                                         quint8 originator = 0, int timeoutMs = 10000);
    QIecTransaction::Handle interrogateCounters(quint16 station, QIecCounterInterrogationCommand command = {},
                                                quint8 originator = 0, int timeoutMs = 10000);
    QIecTransaction::Handle read(quint16 station, quint32 address, quint8 originator = 0,
                                  int timeoutMs = 10000);
    QIecTransaction::Handle synchronizeClock(quint16 station, QIecCP56Time2a time,
                                             quint8 originator = 0, int timeoutMs = 10000);
    QIecTransaction::Handle test(quint16 station, quint8 originator = 0, int timeoutMs = 10000);
    QIecTransaction::Handle timedTest(quint16 station, quint16 counter, QIecCP56Time2a time,
                                      quint8 originator = 0, int timeoutMs = 10000);
    QIecTransaction::Handle resetProcess(quint16 station, quint8 qualifier = 1,
                                         quint8 originator = 0, int timeoutMs = 10000);
    QIecTransaction::Handle measureDelay(quint16 station, quint8 originator = 0, int timeoutMs = 10000);
    bool loadDelay(quint16 station, quint16 milliseconds, quint8 originator = 0);
    QIecTransaction::Handle loadParameter(quint16 station, quint32 address,
                                          const QIecInformationObject::Payload &parameter,
                                          quint8 originator = 0, int timeoutMs = 10000);
    QIecTransaction::Handle activateParameter(quint16 station, quint32 address, quint8 qualifier,
                                              bool activate, quint8 originator = 0, int timeoutMs = 10000);

    QIecTransaction::Handle execute(QIecAsdu command, int timeoutMs = 10000);
    QIecTransaction::Handle select(QIecAsdu command, int timeoutMs = 10000);
    QIecTransaction::Handle selectAndExecute(QIecAsdu command, int timeoutMs = 10000);
    QIecTransaction::Handle cancelSelection(QIecAsdu command, int timeoutMs = 10000);

signals:
    void initialized(QIecAsdu notification);
    void monitoringReceived(QIecAsdu data);

private:
    QIecTransactionManager m_transactions;
};
