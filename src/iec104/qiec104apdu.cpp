// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "qiec104apdu_p.h"
#include <QtCore/QtEndian>
#include <utility>

namespace {
bool isU(quint8 type)
{
    using F = QIec104Apdu;
    return type == F::StartAct || type == F::StartCon || type == F::StopAct
        || type == F::StopCon || type == F::TestAct || type == F::TestCon;
}
}

QByteArray QIec104Apdu::encode() const
{
    if (ns > 32767 || nr > 32767)
        return {};
    if (type == Information) {
        if (payload.isEmpty() || payload.size() > maxPayload)
            return {};
    } else if (ns || !payload.isEmpty() || (type != Supervisory && (!isU(type) || nr))) {
        return {};
    }
    QByteArray frame(6, 0);
    frame[0] = 0x68;
    frame[1] = char(payload.size() + 4);
    qToLittleEndian<quint16>(type == Information ? ns << 1 : int(type), frame.data() + 2);
    qToLittleEndian<quint16>(nr << 1, frame.data() + 4);
    frame.append(payload);
    return frame;
}

std::optional<QIec104Apdu> QIec104Apdu::decode(QByteArrayView frame)
{
    if (frame.size() < 6 || frame.size() > 255 || frame[0] != 0x68
        || quint8(frame[1]) != frame.size() - 2)
        return {};
    const auto first = qFromLittleEndian<quint16>(frame.data() + 2);
    const auto second = qFromLittleEndian<quint16>(frame.data() + 4);
    if (second & 1)
        return {};
    if (!(first & 1)) {
        if (frame.size() == 6)
            return {};
        return QIec104Apdu{Information, quint16(first >> 1), quint16(second >> 1),
                           QByteArray(frame.data() + 6, frame.size() - 6)};
    }
    if (frame.size() != 6)
        return {};
    if (first == 1)
        return QIec104Apdu{Supervisory, 0, quint16(second >> 1)};
    if (first > 255 || !isU(quint8(first)) || second)
        return {};
    return QIec104Apdu{Type(first)};
}

QIec104Parser::Result QIec104Parser::next(QByteArrayView &bytes, QIec104Apdu &out, QByteArray *wire)
{
    const auto fill = [&](qsizetype size) {
        const auto count = qMin(size - _buffer.size(), bytes.size());
        if (count > 0) {
            _buffer.append(bytes.data(), count);
            bytes = bytes.sliced(count);
        }
        return _buffer.size() >= size;
    };
    const bool header = fill(2);
    if (!_buffer.isEmpty() && _buffer.at(0) != 0x68)
        return Invalid;
    if (!header)
        return More;
    const auto length = quint8(_buffer.at(1));
    if (length < 4 || length > 253)
        return Invalid;
    if (!fill(length + 2))
        return More;
    auto frame = QIec104Apdu::decode(_buffer);
    if (!frame)
        return Invalid;
    out = std::move(*frame);
    if (wire)
        *wire = _buffer;
    reset();
    return Ready;
}
