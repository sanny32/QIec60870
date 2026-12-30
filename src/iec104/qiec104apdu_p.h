// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QByteArray>
#include <optional>

struct QIec104Apdu
{
    enum Type : quint8 {
        Information = 0, Supervisory = 1,
        StartAct = 0x07, StartCon = 0x0b, StopAct = 0x13, StopCon = 0x23,
        TestAct = 0x43, TestCon = 0x83
    };
    static constexpr int maxPayload = 249;
    Type type;
    quint16 ns = 0;
    quint16 nr = 0;
    QByteArray payload{};

    QByteArray encode() const;
    static std::optional<QIec104Apdu> decode(QByteArrayView frame);
};

// Retains only an incomplete APDU. A framing error invalidates the connection.
class QIec104Parser
{
public:
    enum Result { More, Ready, Invalid };
    Result next(QByteArrayView &bytes, QIec104Apdu &out, QByteArray *wire = nullptr);
    void reset() { _buffer.clear(); }

private:
    QByteArray _buffer;
};
