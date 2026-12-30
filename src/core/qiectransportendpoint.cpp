// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiectransportendpoint.h>
#include <QtCore/QLoggingCategory>

Q_LOGGING_CATEGORY(lcQIecTransport, "qiec60870.transport", QtCriticalMsg)

QIecTransportEndpoint::QIecTransportEndpoint(QObject *parent)
    : QIecEndpoint(parent)
{
    connect(this, &QIecEndpoint::errorOccurred, this, &QIecTransportEndpoint::recordError);
    connect(this, &QIecTransportEndpoint::frameSent, this, [this](const QByteArray &frame) {
        ++_statistics.framesSent;
        _statistics.bytesSent += quint64(frame.size());
        qCDebug(lcQIecTransport, "%p TX %lld bytes", static_cast<void *>(this), qlonglong(frame.size()));
    });
    connect(this, &QIecTransportEndpoint::frameReceived, this, [this](const QByteArray &frame) {
        ++_statistics.framesReceived;
        _statistics.bytesReceived += quint64(frame.size());
        qCDebug(lcQIecTransport, "%p RX %lld bytes", static_cast<void *>(this), qlonglong(frame.size()));
    });
    connect(this, &QIecEndpoint::opened, this, [this] {
        qCInfo(lcQIecTransport, "%p opened", static_cast<void *>(this));
    });
    connect(this, &QIecEndpoint::closed, this, [this] {
        qCInfo(lcQIecTransport, "%p closed", static_cast<void *>(this));
    });
}

void QIecTransportEndpoint::recordError(const QString &message)
{
    ++_statistics.errors;
    qCWarning(lcQIecTransport, "%p %s", static_cast<void *>(this), qUtf8Printable(message));
}
