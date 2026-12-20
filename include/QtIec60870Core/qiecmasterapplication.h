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
    QIecTransaction::Handle execute(QIecAsdu command, int timeoutMs = 10000);
    QIecTransaction::Handle select(QIecAsdu command, int timeoutMs = 10000);
    QIecTransaction::Handle selectAndExecute(QIecAsdu command, int timeoutMs = 10000);
    QIecTransaction::Handle cancelSelection(QIecAsdu command, int timeoutMs = 10000);

private:
    QIecTransactionManager m_transactions;
};
