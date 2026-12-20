// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104connection.h"

class QIec104Client : public QIec104Connection
{
    Q_OBJECT
public:
    explicit QIec104Client(QObject *parent = nullptr);
    virtual void connectToHost(const QString &host, quint16 port = 2404,
                               const QIec104ConnectionParameters &parameters = {});
    bool startTransfer();
    bool stopTransfer();

signals:
    // TCP is connected. Wait for dataTransferChanged(true) for STARTDT confirmation.
    void connected();
    void stopConfirmed();
};
