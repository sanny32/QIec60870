// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QByteArray>

struct QIec101Frame
{
    quint8 control = 0;
    quint16 address = 0;
    QByteArray data{};
    bool single = false;

    QByteArray encode(int width) const;
};

// Incremental FT1.2 decoder. Never scans a valid payload for start bytes.
class QIec101Parser
{
public:
    enum Result { More, Ready, Invalid };
    Result next(QByteArrayView &bytes, int width, QIec101Frame &frame, QByteArray *wire = nullptr);
    bool partial() const { return !_buffer.isEmpty(); }
    void reset() { _buffer.clear(); }

private:
    QByteArray _buffer;
};
