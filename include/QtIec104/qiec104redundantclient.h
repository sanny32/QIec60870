// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104client.h"

// Keep standby TCP links open. Only one link issues STARTDT at a time.
// A lost active link ends pending transactions. Commands are never replayed.
class QIec104RedundantClient : public QIecEndpoint
{
    Q_OBJECT
public:
    struct Destination {
        QString host;
        quint16 port = 2404;
    };
    explicit QIec104RedundantClient(QObject *parent = nullptr);
    // The first established link wins. A recovered link stays on standby.
    bool open(const QList<Destination> &destinations,
              QIec104ConnectionParameters parameters = {}, int retryMs = 3000);
    int activeIndex() const { return _active; }
    bool isConnected(int index) const;
    void sendAsdu(const QIecAsdu &asdu) override;
    bool trySendAsdu(const QIecAsdu &asdu) override;
    void close() override;

signals:
    void activeChanged(int index); // -1 while no connection is active.
    void linkError(int index, const QString &message);

private:
    void activate();
    QList<QIec104Client *> _links;
    int _candidate = -1;
    int _active = -1;
};
