// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "qiec101frame_p.h"

namespace {
quint8 checksum(QByteArrayView bytes)
{
    quint8 sum = 0;
    for (char b : bytes)
        sum += quint8(b);
    return sum;
}
}

QByteArray QIec101Frame::encode(int width) const
{
    if (width < 0 || width > 2 || data.size() > 254 - width || (width == 1 && address > 255))
        return {};
    if (single)
        return QByteArray(1, char(0xe5));
    QByteArray out;
    if (data.isEmpty()) {
        out.append(char(0x10));
    } else {
        const auto length = char(1 + width + data.size());
        out.append(char(0x68)).append(length).append(length).append(char(0x68));
    }
    const auto offset = out.size();
    out.append(char(control));
    for (int i = 0; i < width; ++i)
        out.append(char(address >> (8 * i)));
    out.append(data);
    out.append(char(checksum(QByteArrayView(out).sliced(offset))));
    out.append(char(0x16));
    return out;
}

QIec101Parser::Result QIec101Parser::next(QByteArrayView &bytes, int width, QIec101Frame &frame, QByteArray *wire)
{
    if (width < 0 || width > 2)
        return Invalid;
    while (true) {
        if (_buffer.isEmpty()) {
            if (bytes.isEmpty())
                return More;
            _buffer.append(bytes[0]);
            bytes = bytes.sliced(1);
        }
        const auto start = quint8(_buffer.at(0));
        if (start == 0xe5) {
            if (wire)
                *wire = _buffer;
            reset();
            frame = {0, 0, {}, true};
            return Ready;
        }
        const int offset = start == 0x68 ? 4 : 1;
        if ((start != 0x10 && start != 0x68)
            || (offset == 4 && ((_buffer.size() >= 2 && quint8(_buffer.at(1)) <= width + 1)
                || (_buffer.size() >= 3 && _buffer.at(1) != _buffer.at(2))
                || (_buffer.size() >= 4 && _buffer.at(3) != 0x68)))) {
            _buffer.remove(0, 1);
            return Invalid;
        }
        const int length = offset == 1 ? width + 1 : (_buffer.size() < 2 ? 0 : quint8(_buffer.at(1)));
        const int total = offset + length + 2;
        if (_buffer.size() < total) {
            if (bytes.isEmpty())
                return More;
            _buffer.append(bytes[0]);
            bytes = bytes.sliced(1);
            continue;
        }
        const QByteArrayView view(_buffer);
        if (view[total - 1] != 0x16 || quint8(view[total - 2]) != checksum(view.sliced(offset, length))) {
            reset();
            return Invalid;
        }
        frame = {quint8(view[offset]), 0, _buffer.mid(offset + 1 + width, length - 1 - width)};
        for (int i = 0; i < width; ++i)
            frame.address |= quint16(quint8(view[offset + 1 + i])) << (8 * i);
        if (wire)
            *wire = _buffer;
        reset();
        return Ready;
    }
}
