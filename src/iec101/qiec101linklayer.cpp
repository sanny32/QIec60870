// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "qiec101linklayer_p.h"
#include <limits>
#include <utility>

namespace {
constexpr quint8 prm = 0x40, fcb = 0x20, fcv = 0x10, acd = 0x20, dfc = 0x10;
constexpr quint8 reset = 0, test = 2, confirmed = 3, unconfirmed = 4;
constexpr quint8 status = 9, class1 = 10, class2 = 11;
constexpr quint8 ack = 0, nack = 1, dataReply = 8, emptyReply = 9, statusReply = 11;
}

QIec101LinkLayer::QIec101LinkLayer(bool master, const Params &parameters, QObject *parent)
    : QObject(parent), _master(master), _params(parameters), _timer(this), _partial(this)
{
    _peers.insert(parameters.linkAddress, Peer{});
    _timer.setSingleShot(true);
    _timer.setTimerType(Qt::PreciseTimer);
    _partial.setSingleShot(true);
    connect(&_timer, &QTimer::timeout, this, [this] {
        if (_pending)
            timeout();
        else
            dispatch();
    });
    connect(&_partial, &QTimer::timeout, this, [this] {
        _parser.reset();
        emit errorOccurred(_params.linkAddress, QStringLiteral("Incomplete FT1.2 frame"));
    });
}

void QIec101LinkLayer::start()
{
    _running = true;
    _clock.start();
    schedule();
}

void QIec101LinkLayer::stop()
{
    _running = false;
    _timer.stop();
    _partial.stop();
    _pending.reset();
}

bool QIec101LinkLayer::addStation(quint16 address)
{
    if (!_master || balanced() || address >= _params.broadcastAddress() || _peers.contains(address))
        return false;
    _peers.insert(address, Peer{});
    schedule();
    return true;
}

void QIec101LinkLayer::removeStation(quint16 address)
{
    if (address == _params.linkAddress || !_peers.remove(address))
        return;
    if (_pending && _pending->address == address) {
        // Keep the response slot reserved until its deadline. A late E5
        // carries no address and must not acknowledge another station.
        _pending->bytes.clear();
    }
}

bool QIec101LinkLayer::ready(quint16 address) const
{
    auto it = _peers.constFind(address);
    return _running && it != _peers.cend() && (primary() ? it->phase == Phase::Online : _reset);
}

bool QIec101LinkLayer::send(quint16 address, const QByteArray &data, DataClass priority)
{
    auto it = _peers.find(address);
    if (!_running || it == _peers.end() || data.isEmpty() || data.size() > _params.application.maxAsduSize)
        return false;
    auto &queue = priority == DataClass::Class1 ? it->high : it->low;
    if (queue.size() >= _params.queueCapacity)
        return false;
    queue.enqueue(data);
    schedule();
    return true;
}

bool QIec101LinkLayer::poll(quint16 address, DataClass priority)
{
    auto it = _peers.find(address);
    if (!_running || !_master || balanced() || it == _peers.end())
        return false;
    if (priority == DataClass::Class1)
        it->acd = true;
    else
        it->poll2 = true;
    schedule();
    return true;
}

bool QIec101LinkLayer::broadcast(const QByteArray &data)
{
    if (!_running || !_master || balanced() || data.isEmpty() || data.size() > _params.application.maxAsduSize
        || _broadcasts.size() >= _params.queueCapacity)
        return false;
    _broadcasts.enqueue(data);
    schedule();
    return true;
}

void QIec101LinkLayer::schedule()
{
    if (!_running || !primary() || _pending)
        return;
    const auto now = _clock.elapsed();
    auto delay = std::numeric_limits<qint64>::max();
    if (!_broadcasts.isEmpty())
        delay = 0;
    for (auto it = _peers.cbegin(); it != _peers.cend(); ++it) {
        if (it->phase == Phase::Online && !it->dfc) {
            if (it->acd || it->poll2 || !it->high.isEmpty() || !it->low.isEmpty())
                delay = 0;
            if (balanced() && !_params.linkTestMs)
                continue;
        }
        delay = qMin(delay, it->due - now);
    }
    if (delay != std::numeric_limits<qint64>::max())
        _timer.start(int(qMax<qint64>(0, delay)));
}

void QIec101LinkLayer::dispatch()
{
    if (!_running || _pending)
        return;
    if (!_broadcasts.isEmpty()) {
        const QIec101Frame frame{prm | unconfirmed, _params.broadcastAddress(), _broadcasts.dequeue()};
        emit frameReady(frame.encode(_params.linkAddressSize));
        schedule();
        return;
    }
    // One outstanding request on a multidrop bus. Rotate even on ACD.
    auto it = _peers.upperBound(_last);
    for (qsizetype n = 0; n < _peers.size(); ++n, ++it) {
        if (it == _peers.end())
            it = _peers.begin();
        auto &peer = it.value();
        const bool due = peer.due <= _clock.elapsed();
        quint8 fn;
        QByteArray data;
        if (peer.dfc || peer.phase != Phase::Online) {
            if (!due)
                continue;
            fn = peer.dfc || peer.phase == Phase::Status ? status : reset;
        } else if (!balanced() && peer.acd) {
            fn = class1;
        } else if (!peer.high.isEmpty() || !peer.low.isEmpty()) {
            fn = confirmed;
            data = (peer.high.isEmpty() ? peer.low : peer.high).dequeue();
        } else if (balanced() && _params.linkTestMs && due) {
            fn = test;
        } else if (!balanced() && (peer.poll2 || due)) {
            fn = class2;
            peer.poll2 = false;
        } else {
            continue;
        }
        quint8 control = direction() | prm | fn;
        if (fn != status && fn != reset)
            control |= fcv | (peer.fcb ? fcb : 0);
        _last = it.key();
        const QIec101Frame frame{control, balanced() ? remote() : _last, data};
        _pending = Pending{_last, fn, frame.encode(_params.linkAddressSize)};
        _timer.start(_params.responseTimeoutMs);
        emit frameReady(_pending->bytes);
        return;
    }
    schedule();
}

void QIec101LinkLayer::timeout()
{
    if (_pending->bytes.isEmpty()) {
        _pending.reset();
        schedule();
        return;
    }
    if (_pending->retries >= _params.maxRetries) {
        failed(QStringLiteral("IEC 101 link timeout"));
        return;
    }
    ++_pending->retries;
    emit retrying();
    _timer.start(_params.responseTimeoutMs);
    emit frameReady(_pending->bytes);
}

void QIec101LinkLayer::failed(const QString &reason)
{
    const auto address = _pending->address;
    _pending.reset();
    _timer.stop();
    auto &peer = _peers[address];
    const bool notify = peer.phase == Phase::Online || !peer.high.isEmpty() || !peer.low.isEmpty();
    peer = Peer{};
    peer.due = _clock.elapsed() + _params.reconnectMs;
    if (notify)
        emit linkChanged(address, false);
    emit errorOccurred(address, reason);
    schedule();
}

void QIec101LinkLayer::receiveBytes(QByteArrayView bytes)
{
    while (_running && (!bytes.isEmpty() || _parser.partial())) {
        QIec101Frame frame;
        QByteArray wire;
        const auto result = _parser.next(bytes, _params.linkAddressSize, frame, &wire);
        if (result == QIec101Parser::More)
            break;
        if (result == QIec101Parser::Invalid) {
            emit errorOccurred(_params.linkAddress, QStringLiteral("Invalid FT1.2 frame"));
            continue;
        }
        emit frameReceived(wire);
        if (!_running)
            return;
        if (!frame.single && (balanced() ? (frame.control & 0x80) == direction() : (frame.control & 0x80) != 0))
            continue;
        if (frame.control & prm)
            handlePrimary(frame);
        else
            handleResponse(frame);
    }
    if (_running && _parser.partial())
        _partial.start(_params.frameTimeoutMs);
    else
        _partial.stop();
}

void QIec101LinkLayer::handleResponse(const QIec101Frame &frame)
{
    if (!_pending || _pending->bytes.isEmpty() || (!frame.single && _params.linkAddressSize
        && frame.address != (balanced() ? remote() : _pending->address)))
        return;
    const auto address = _pending->address;
    const auto fn = _pending->function;
    const bool polling = fn == class1 || fn == class2;
    const int code = frame.single && polling ? emptyReply : frame.control & 15;
    if ((code == dataReply) != !frame.data.isEmpty())
        return;
    auto &peer = _peers[address];
    if (code == nack && (frame.control & dfc)) {
        // The rejected transaction has not consumed its FCB. Resume it after
        // a status probe reports that the secondary can accept data again.
        if (fn != status)
            peer.suspended = *_pending;
        peer.dfc = true;
        peer.due = _clock.elapsed() + _params.pollIntervalMs;
        _pending.reset();
        _timer.stop();
        schedule();
        return;
    }
    if (code == 14 || code == 15) {
        failed(QStringLiteral("Link service unavailable"));
        return;
    }
    const bool valid = polling ? (code == dataReply || code == emptyReply)
                               : code == (fn == status ? statusReply : ack);
    if (!valid)
        return;

    _pending.reset();
    _timer.stop();
    peer.dfc = frame.control & dfc;
    if (!balanced())
        peer.acd = (frame.control & acd) || (peer.acd && fn != class1);
    peer.due = _clock.elapsed() + (balanced() && !peer.dfc ? _params.linkTestMs : _params.pollIntervalMs);
    if (fn == status) {
        if (peer.phase == Phase::Status)
            peer.phase = Phase::Reset;
        if (!peer.dfc) {
            peer.due = 0;
            if (peer.suspended) {
                _pending = std::exchange(peer.suspended, std::nullopt);
                _timer.start(_params.responseTimeoutMs);
                emit frameReady(_pending->bytes);
                return;
            }
        }
    } else if (fn == reset) {
        peer.phase = Phase::Online;
        peer.fcb = true;
        emit linkChanged(address, true);
    } else {
        peer.fcb = !peer.fcb;
        if (code == dataReply)
            emit userDataReceived(address, frame.data);
    }
    schedule();
}

void QIec101LinkLayer::reply(quint8 function, const QByteArray &data, bool remember)
{
    quint8 control = direction() | function;
    if (_busy)
        control |= dfc;
    if (!balanced() && !_peers[_params.linkAddress].high.isEmpty())
        control |= acd;
    const bool single = _params.singleCharAck && (function == ack || function == emptyReply)
        && !(control & (acd | dfc));
    const auto bytes = QIec101Frame{control, local(), data, single}.encode(_params.linkAddressSize);
    if (remember) {
        _lastResponse = bytes;
        _expected = !_expected;
    }
    emit frameReady(bytes);
}

void QIec101LinkLayer::handlePrimary(const QIec101Frame &frame)
{
    if (_master && !balanced())
        return;
    const auto fn = frame.control & 15;
    const bool global = !balanced() && frame.address == _params.broadcastAddress();
    if (!global && _params.linkAddressSize && frame.address != local())
        return;
    const bool counted = fn == test || fn == confirmed || fn == class1 || fn == class2;
    const bool carriesData = fn == confirmed || fn == unconfirmed;
    if (counted != bool(frame.control & fcv) || carriesData != !frame.data.isEmpty())
        return;
    if (fn == unconfirmed) {
        if (!_busy)
            emit userDataReceived(_params.linkAddress, frame.data);
        return;
    }
    if (global)
        return;
    if (fn == status) {
        reply(statusReply);
        return;
    }
    if (fn == reset) {
        const bool changed = !_reset;
        _reset = true;
        _expected = true;
        _lastResponse.clear();
        reply(ack);
        if (changed && !balanced() && _running)
            emit linkChanged(_params.linkAddress, true);
        return;
    }
    if (!counted || (balanced() && (fn == class1 || fn == class2)) || (!balanced() && fn == test)) {
        reply(15);
        return;
    }
    if (!_reset) {
        reply(nack);
        return;
    }
    if (bool(frame.control & fcb) != _expected) {
        if (!_lastResponse.isEmpty())
            emit frameReady(_lastResponse);
        return;
    }
    if (_busy) {
        reply(nack);
        return;
    }
    if (fn == confirmed || fn == test) {
        reply(ack, {}, true);
        if (fn == confirmed && _running)
            emit userDataReceived(_params.linkAddress, frame.data);
        return;
    }
    auto &peer = _peers[_params.linkAddress];
    auto &queue = fn == class1 ? peer.high : peer.low;
    if (queue.isEmpty())
        reply(emptyReply, {}, true);
    else
        reply(dataReply, queue.dequeue(), true);
}
