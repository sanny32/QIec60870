// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104apdu_p.h"
#include <QtIec104/qiec104connectionparameters.h>
#include <QtCore/QQueue>
#include <QtCore/QTimer>
#include <functional>

// One instance per TCP connection. An injected monotonic millisecond clock
// disables automatic scheduling; call checkTimeouts() when advancing it.
class QIec104Apci : public QObject
{
    Q_OBJECT
public:
    enum class Role { Client, Server };
    enum class State { Disconnected, Connecting, Stopped, Starting, Active, Stopping, Failed };
    using Clock = std::function<qint64()>;

    explicit QIec104Apci(Role role, QIec104ConnectionParameters parameters = {},
                         QObject *parent = nullptr, Clock clock = {});
    bool beginConnect();
    bool connected();
    void disconnected();
    bool startTransfer();
    bool stopTransfer();
    bool testConnection();
    void receiveBytes(QByteArrayView bytes);
    // FIFO survives STOPDT, but not a disconnect. False means not accepted.
    bool sendPayload(QByteArrayView asdu);
    // Group events stay in the shared queue until acknowledged.
    bool sendGroupEvent(const QByteArray &asdu);
    void checkTimeouts();

    State state() const { return _state; }
    qsizetype queued() const { return _queue.size(); }
    qsizetype outstanding() const { return _sent.size(); }

signals:
    void frameReceived(const QByteArray &frame);
    void apduReady(const QByteArray &apdu);
    void payloadReceived(const QByteArray &asdu);
    void dataTransferChanged(bool active);
    void queueSpaceAvailable();
    void windowAvailable();
    void groupAcknowledged(int count);
    void stopConfirmed();
    void errorOccurred(const QString &message);

private:
    using Frame = QIec104Apdu;
    bool online() const;
    void fail(const QString &reason);
    void clear();
    void handle(const Frame &frame);
    void handleControl(Frame::Type type);
    void flush();
    void transmit(const QByteArray &asdu, bool group);
    void acknowledge();
    void sendControl(Frame::Type type);
    void finishStop();
    void schedule();
    qint64 now() const;

    Role _role;
    QIec104ConnectionParameters _params;
    Clock _clock;
    QTimer _timer;
    State _state = State::Disconnected;
    QIec104Parser _parser;
    QQueue<QByteArray> _queue;
    struct Sent { qint64 time; bool group; };
    QQueue<Sent> _sent;
    quint16 _send = 0;
    quint16 _receive = 0;
    quint16 _pendingAck = 0;
    bool _flushing = false;
    qint64 _idleSince = 0;
    qint64 _ackSince = 0;
    std::optional<qint64> _controlSince;
    std::optional<qint64> _testSince;
};
