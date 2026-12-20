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
    void checkTimeouts();

    State state() const { return m_state; }
    qsizetype queued() const { return m_queue.size(); }
    qsizetype outstanding() const { return m_sent.size(); }

signals:
    void apduReady(const QByteArray &apdu);
    void payloadReceived(const QByteArray &asdu);
    void dataTransferChanged(bool active);
    void queueSpaceAvailable();
    void errorOccurred(const QString &message);

private:
    using Frame = QIec104Apdu;
    bool online() const;
    void fail(const QString &reason);
    void clear();
    void handle(const Frame &frame);
    void handleControl(Frame::Type type);
    void flush();
    void acknowledge();
    void sendControl(Frame::Type type);
    void finishStop();
    void schedule();
    qint64 now() const;

    Role m_role;
    QIec104ConnectionParameters m_params;
    Clock m_clock;
    QTimer m_timer;
    State m_state = State::Disconnected;
    QIec104Parser m_parser;
    QQueue<QByteArray> m_queue;
    QQueue<qint64> m_sent;
    quint16 m_send = 0;
    quint16 m_receive = 0;
    quint16 m_pendingAck = 0;
    bool m_flushing = false;
    qint64 m_idleSince = 0;
    qint64 m_ackSince = 0;
    std::optional<qint64> m_controlSince;
    std::optional<qint64> m_testSince;
};
