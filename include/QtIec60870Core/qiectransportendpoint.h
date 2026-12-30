// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecendpoint.h"

struct QIecTrafficStatistics
{
    quint64 framesSent = 0;
    quint64 framesReceived = 0;
    quint64 bytesSent = 0;
    quint64 bytesReceived = 0;
    quint64 errors = 0;
    quint64 retries = 0;
};

// One physical serial line or TCP connection. Counters survive reconnects.
// Frame signals carry plaintext protocol bytes, including when TLS is enabled.
class QIecTransportEndpoint : public QIecEndpoint
{
    Q_OBJECT
public:
    QIecTrafficStatistics statistics() const { return _statistics; }
    void resetStatistics() { _statistics = {}; }

signals:
    void frameSent(const QByteArray &frame);
    void frameReceived(const QByteArray &frame);

protected:
    explicit QIecTransportEndpoint(QObject *parent);
    void recordError(const QString &message);
    void recordRetry() { ++_statistics.retries; }

private:
    QIecTrafficStatistics _statistics;
};
