// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec101frame_p.h"
#include <QtIec101/qiec101parameters.h>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMap>
#include <QtCore/QQueue>
#include <QtCore/QTimer>
#include <optional>

class QIec101LinkLayer : public QObject
{
    Q_OBJECT
public:
    using Params = QIec101Parameters;
    using DataClass = Params::DataClass;
    QIec101LinkLayer(bool master, const Params &parameters, QObject *parent = nullptr);
    void start();
    void stop();
    bool addStation(quint16 address);
    void removeStation(quint16 address);
    bool ready(quint16 address) const;
    bool send(quint16 address, const QByteArray &data, DataClass priority);
    bool poll(quint16 address, DataClass priority);
    bool broadcast(const QByteArray &data);
    void setBusy(bool busy) { _busy = busy; }
    void receiveBytes(QByteArrayView bytes);

signals:
    void frameReceived(const QByteArray &frame);
    void retrying();
    void frameReady(QByteArray frame);
    void userDataReceived(quint16 address, QByteArray data);
    void linkChanged(quint16 address, bool ready);
    void errorOccurred(quint16 address, QString message);

private:
    enum class Phase { Status, Reset, Online };
    struct Pending {
        quint16 address;
        quint8 function;
        QByteArray bytes;
        int retries = 0;
    };
    struct Peer {
        std::optional<Pending> suspended;
        Phase phase = Phase::Status;
        bool fcb = true;
        bool acd = false;
        bool dfc = false;
        bool poll2 = false;
        qint64 due = 0;
        QQueue<QByteArray> high, low;
    };
    bool balanced() const { return _params.mode == Params::Mode::Balanced; }
    bool primary() const { return _master || balanced(); }
    quint8 direction() const { return balanced() && _params.masterDir == _master ? 0x80 : 0; }
    quint16 local() const { return _master ? _params.masterAddress : _params.linkAddress; }
    quint16 remote() const { return _master ? _params.linkAddress : _params.masterAddress; }
    void schedule();
    void dispatch();
    void timeout();
    void failed(const QString &reason);
    void handlePrimary(const QIec101Frame &frame);
    void handleResponse(const QIec101Frame &frame);
    void reply(quint8 function, const QByteArray &data = {}, bool remember = false);

    bool _master;
    Params _params;
    QMap<quint16, Peer> _peers;
    QQueue<QByteArray> _broadcasts;
    std::optional<Pending> _pending;
    quint16 _last = 0;
    bool _running = false;
    bool _busy = false;
    bool _reset = false;
    bool _expected = true;
    QByteArray _lastResponse;
    QIec101Parser _parser;
    QTimer _timer, _partial;
    QElapsedTimer _clock;
};
