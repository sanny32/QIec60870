// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtCore/QtEndian>
#include <cstring>
#include <limits>

namespace {
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);

enum class Kind {
    Single, Double, Normalized, Scaled, Floating, NormalizedWithoutQuality,
    IntegratedTotal, EndOfInitialization, SingleCommand, DoubleCommand, Interrogation,
    CounterInterrogation, Read, ClockSynchronization, Test, ResetProcess, DelayAcquisition, TimedTest,
    Step, BitString, ProtectionEvent, ProtectionStart, ProtectionOutput, PackedPoints,
    Regulating, NormalizedSetpoint, ScaledSetpoint, FloatSetpoint, BitStringCommand,
    NormalizedParameter, ScaledParameter, FloatParameter, ParameterActivation,
    FileReady, SectionReady, FileCall, LastSection, FileAck, FileSegment, Directory, QueryLog
};

struct Format
{
    quint8 type;
    Kind kind;
    int payloadSize;
    int timeSize;

    bool requiresZeroAddress() const
    {
        return kind == Kind::EndOfInitialization || (type >= 100 && type <= 107 && kind != Kind::Read);
    }

    bool singleObjectOnly() const
    {
        return (type >= 45 && kind != Kind::Directory)
            || kind == Kind::ProtectionStart || kind == Kind::ProtectionOutput;
    }
};

const Format *formatFor(quint8 type)
{
    static constexpr Format formats[] = {
        {1, Kind::Single, 1, 0}, {2, Kind::Single, 1, 3},
        {3, Kind::Double, 1, 0}, {4, Kind::Double, 1, 3},
        {5, Kind::Step, 2, 0}, {6, Kind::Step, 2, 3},
        {7, Kind::BitString, 5, 0}, {8, Kind::BitString, 5, 3},
        {9, Kind::Normalized, 3, 0}, {10, Kind::Normalized, 3, 3},
        {11, Kind::Scaled, 3, 0}, {12, Kind::Scaled, 3, 3},
        {13, Kind::Floating, 5, 0}, {14, Kind::Floating, 5, 3},
        {15, Kind::IntegratedTotal, 5, 0}, {16, Kind::IntegratedTotal, 5, 3},
        {17, Kind::ProtectionEvent, 3, 3}, {18, Kind::ProtectionStart, 4, 3},
        {19, Kind::ProtectionOutput, 4, 3}, {20, Kind::PackedPoints, 5, 0},
        {21, Kind::NormalizedWithoutQuality, 2, 0},
        {30, Kind::Single, 1, 7}, {31, Kind::Double, 1, 7},
        {32, Kind::Step, 2, 7}, {33, Kind::BitString, 5, 7},
        {34, Kind::Normalized, 3, 7}, {35, Kind::Scaled, 3, 7},
        {36, Kind::Floating, 5, 7}, {37, Kind::IntegratedTotal, 5, 7},
        {38, Kind::ProtectionEvent, 3, 7}, {39, Kind::ProtectionStart, 4, 7},
        {40, Kind::ProtectionOutput, 4, 7},
        {45, Kind::SingleCommand, 1, 0}, {46, Kind::DoubleCommand, 1, 0},
        {47, Kind::Regulating, 1, 0}, {48, Kind::NormalizedSetpoint, 3, 0},
        {49, Kind::ScaledSetpoint, 3, 0}, {50, Kind::FloatSetpoint, 5, 0},
        {51, Kind::BitStringCommand, 4, 0},
        {58, Kind::SingleCommand, 1, 7}, {59, Kind::DoubleCommand, 1, 7},
        {60, Kind::Regulating, 1, 7}, {61, Kind::NormalizedSetpoint, 3, 7},
        {62, Kind::ScaledSetpoint, 3, 7}, {63, Kind::FloatSetpoint, 5, 7},
        {64, Kind::BitStringCommand, 4, 7},
        {70, Kind::EndOfInitialization, 1, 0},
        {100, Kind::Interrogation, 1, 0}, {101, Kind::CounterInterrogation, 1, 0},
        {102, Kind::Read, 0, 0}, {103, Kind::ClockSynchronization, 0, 7},
        {104, Kind::Test, 2, 0}, {105, Kind::ResetProcess, 1, 0},
        {106, Kind::DelayAcquisition, 2, 0}, {107, Kind::TimedTest, 2, 7},
        {110, Kind::NormalizedParameter, 3, 0}, {111, Kind::ScaledParameter, 3, 0},
        {112, Kind::FloatParameter, 5, 0}, {113, Kind::ParameterActivation, 1, 0},
        {120, Kind::FileReady, 6, 0}, {121, Kind::SectionReady, 7, 0},
        {122, Kind::FileCall, 4, 0}, {123, Kind::LastSection, 5, 0},
        {124, Kind::FileAck, 4, 0}, {125, Kind::FileSegment, 4, 0}, // Plus LOS bytes
        {126, Kind::Directory, 6, 7}, {127, Kind::QueryLog, 16, 0}
    };
    for (const auto &format : formats) {
        if (format.type == type)
            return &format;
    }
    return nullptr;
}

std::nullopt_t fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return std::nullopt;
}

int headerSize(const QIecApplicationParameters &p)
{
    return 2 + p.causeOfTransmissionSize + p.commonAddressSize;
}

std::optional<int> fixedWireSize(const Format &format, const QIecApplicationParameters &p,
                                 qsizetype count, bool sequence, QString *error)
{
    if (count < 1 || count > 127 || (format.singleObjectOnly() && count != 1))
        return fail(error, QStringLiteral("Invalid ASDU object count"));
    if (format.kind == Kind::Directory && !sequence)
        return fail(error, QStringLiteral("File directory requires SQ"));
    if (sequence && format.kind != Kind::Directory && (format.singleObjectOnly() || format.timeSize))
        return fail(error, QStringLiteral("SQ is forbidden for this ASDU type"));

    const int size = headerSize(p) + (sequence ? 1 : int(count)) * p.informationObjectAddressSize
        + int(count) * (format.payloadSize + format.timeSize);
    if (size > p.maxAsduSize)
        return fail(error, QStringLiteral("ASDU exceeds configured size limit"));
    return size;
}

bool fits(quint32 value, int width)
{
    return value < (1u << (8 * width));
}

void appendNumber(QByteArray &out, quint32 value, int width)
{
    const auto le = qToLittleEndian(value);
    out.append(reinterpret_cast<const char *>(&le), width);
}

quint32 readAddress(const uchar *&ptr, int width)
{
    quint32 value = 0;
    for (int i = 0; i < width; ++i)
        value |= quint32(*ptr++) << (8 * i);
    return value;
}

quint8 qualityBits(const QIecQuality &q)
{
    return q.overflow | (q.blocked << 4) | (q.substituted << 5)
        | (q.notTopical << 6) | (q.invalid << 7);
}

QIecQuality quality(quint8 bits)
{
    return {bool(bits & 1), bool(bits & 0x10), bool(bits & 0x20),
            bool(bits & 0x40), bool(bits & 0x80)};
}

quint8 protectionBits(const QIecProtectionQuality &q)
{
    return (q.elapsedTimeInvalid << 3) | (q.blocked << 4) | (q.substituted << 5)
        | (q.notTopical << 6) | (q.invalid << 7);
}

QIecProtectionQuality protectionQuality(quint8 bits)
{
    return {bool(bits & 8), bool(bits & 0x10), bool(bits & 0x20),
            bool(bits & 0x40), bool(bits & 0x80)};
}

void appendFloat(QByteArray &out, float value)
{
    quint32 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    appendNumber(out, bits, 4);
}

float readFloat(const uchar *ptr)
{
    const auto bits = qFromLittleEndian<quint32>(ptr);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool writePayload(QByteArray &out, Kind kind, const QIecInformationObject::Payload &payload)
{
    switch (kind) {
    case Kind::Single: {
        const auto *v = std::get_if<QIecSinglePoint>(&payload);
        if (!v || v->quality.overflow)
            return false;
        out.append(char(qualityBits(v->quality) | v->value));
        break;
    }
    case Kind::Double: {
        const auto *v = std::get_if<QIecDoublePoint>(&payload);
        if (!v || v->quality.overflow || quint8(v->value) > 3)
            return false;
        out.append(char(qualityBits(v->quality) | quint8(v->value)));
        break;
    }
    case Kind::Normalized:
    case Kind::NormalizedWithoutQuality: {
        const auto *v = std::get_if<QIecNormalizedValue>(&payload);
        if (!v || (kind == Kind::NormalizedWithoutQuality && qualityBits(v->quality)))
            return false;
        appendNumber(out, quint16(v->rawValue), 2);
        if (kind == Kind::Normalized)
            out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::Scaled: {
        const auto *v = std::get_if<QIecScaledValue>(&payload);
        if (!v)
            return false;
        appendNumber(out, quint16(v->value), 2);
        out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::Floating: {
        const auto *v = std::get_if<QIecFloatValue>(&payload);
        if (!v)
            return false;
        appendFloat(out, v->value);
        out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::Step: {
        const auto *v = std::get_if<QIecStepPosition>(&payload);
        if (!v || v->value < -64 || v->value > 63)
            return false;
        out.append(char((v->value & 0x7f) | (v->transient << 7)));
        out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::BitString: {
        const auto *v = std::get_if<QIecBitString>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->value, 4);
        out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::PackedPoints: {
        const auto *v = std::get_if<QIecPackedSinglePoints>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->status, 2);
        appendNumber(out, v->changes, 2);
        out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::ProtectionEvent: {
        const auto *v = std::get_if<QIecProtectionEvent>(&payload);
        if (!v || quint8(v->state) > 3 || v->elapsedMs > 59999)
            return false;
        out.append(char(quint8(v->state) | protectionBits(v->quality)));
        appendNumber(out, v->elapsedMs, 2);
        break;
    }
    case Kind::ProtectionStart: {
        const auto *v = std::get_if<QIecProtectionStart>(&payload);
        if (!v || v->events > 0x3f || v->relayDurationMs > 59999)
            return false;
        out.append(char(v->events));
        out.append(char(protectionBits(v->quality)));
        appendNumber(out, v->relayDurationMs, 2);
        break;
    }
    case Kind::ProtectionOutput: {
        const auto *v = std::get_if<QIecProtectionOutput>(&payload);
        if (!v || v->circuits > 0x0f || v->operatingMs > 59999)
            return false;
        out.append(char(v->circuits));
        out.append(char(protectionBits(v->quality)));
        appendNumber(out, v->operatingMs, 2);
        break;
    }
    case Kind::Regulating: {
        const auto *v = std::get_if<QIecRegulatingCommand>(&payload);
        if (!v || v->qualifier > 31 || quint8(v->direction) < 1 || quint8(v->direction) > 2)
            return false;
        out.append(char((v->select << 7) | (v->qualifier << 2) | quint8(v->direction)));
        break;
    }
    case Kind::NormalizedSetpoint: {
        const auto *v = std::get_if<QIecNormalizedSetpoint>(&payload);
        if (!v || v->qualifier > 127)
            return false;
        appendNumber(out, quint16(v->rawValue), 2);
        out.append(char(v->qualifier | (v->select << 7)));
        break;
    }
    case Kind::ScaledSetpoint: {
        const auto *v = std::get_if<QIecScaledSetpoint>(&payload);
        if (!v || v->qualifier > 127)
            return false;
        appendNumber(out, quint16(v->value), 2);
        out.append(char(v->qualifier | (v->select << 7)));
        break;
    }
    case Kind::FloatSetpoint: {
        const auto *v = std::get_if<QIecFloatSetpoint>(&payload);
        if (!v || v->qualifier > 127)
            return false;
        appendFloat(out, v->value);
        out.append(char(v->qualifier | (v->select << 7)));
        break;
    }
    case Kind::NormalizedParameter: {
        const auto *v = std::get_if<QIecNormalizedParameter>(&payload);
        if (!v)
            return false;
        appendNumber(out, quint16(v->rawValue), 2);
        out.append(char(v->qualifier));
        break;
    }
    case Kind::ScaledParameter: {
        const auto *v = std::get_if<QIecScaledParameter>(&payload);
        if (!v)
            return false;
        appendNumber(out, quint16(v->value), 2);
        out.append(char(v->qualifier));
        break;
    }
    case Kind::FloatParameter: {
        const auto *v = std::get_if<QIecFloatParameter>(&payload);
        if (!v)
            return false;
        appendFloat(out, v->value);
        out.append(char(v->qualifier));
        break;
    }
    case Kind::BitStringCommand: {
        const auto *v = std::get_if<QIecBitStringCommand>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->value, 4);
        break;
    }
    case Kind::ParameterActivation: {
        const auto *v = std::get_if<QIecParameterActivation>(&payload);
        if (!v)
            return false;
        out.append(char(v->qualifier));
        break;
    }
    case Kind::FileReady: {
        const auto *v = std::get_if<QIecFileReady>(&payload);
        if (!v || !fits(v->length, 3))
            return false;
        appendNumber(out, v->file, 2);
        appendNumber(out, v->length, 3);
        out.append(char(v->qualifier));
        break;
    }
    case Kind::SectionReady: {
        const auto *v = std::get_if<QIecSectionReady>(&payload);
        if (!v || !fits(v->length, 3))
            return false;
        appendNumber(out, v->file, 2);
        out.append(char(v->section));
        appendNumber(out, v->length, 3);
        out.append(char(v->qualifier));
        break;
    }
    case Kind::Directory: {
        const auto *v = std::get_if<QIecDirectoryEntry>(&payload);
        if (!v || !fits(v->length, 3))
            return false;
        appendNumber(out, v->file, 2);
        appendNumber(out, v->length, 3);
        out.append(char(v->status));
        break;
    }
    case Kind::FileCall: {
        const auto *v = std::get_if<QIecFileCall>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->file, 2);
        out.append(char(v->section));
        out.append(char(v->qualifier));
        break;
    }
    case Kind::FileAck: {
        const auto *v = std::get_if<QIecFileAck>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->file, 2);
        out.append(char(v->section));
        out.append(char(v->qualifier));
        break;
    }
    case Kind::LastSection: {
        const auto *v = std::get_if<QIecLastSection>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->file, 2);
        out.append(char(v->section));
        out.append(char(v->qualifier));
        out.append(char(v->checksum));
        break;
    }
    case Kind::FileSegment: {
        const auto *v = std::get_if<QIecFileSegment>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->file, 2);
        out.append(char(v->section));
        out.append(char(v->data.size()));
        out.append(v->data);
        break;
    }
    case Kind::QueryLog: {
        const auto *v = std::get_if<QIecQueryLog>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->file, 2);
        out.append(reinterpret_cast<const char *>(v->start.bytes.data()), 7);
        out.append(reinterpret_cast<const char *>(v->end.bytes.data()), 7);
        break;
    }
    case Kind::SingleCommand: {
        const auto *v = std::get_if<QIecSingleCommand>(&payload);
        if (!v || v->qualifier > 31)
            return false;
        out.append(char((v->select << 7) | (v->qualifier << 2) | v->value));
        break;
    }
    case Kind::DoubleCommand: {
        const auto *v = std::get_if<QIecDoubleCommand>(&payload);
        if (!v || v->qualifier > 31 || (v->value != QIecDoubleCommandState::Off
                                         && v->value != QIecDoubleCommandState::On))
            return false;
        out.append(char((v->select << 7) | (v->qualifier << 2) | quint8(v->value)));
        break;
    }
    case Kind::IntegratedTotal: {
        const auto *v = std::get_if<QIecIntegratedTotal>(&payload);
        if (!v || v->sequenceNumber > 31)
            return false;
        appendNumber(out, quint32(v->value), 4);
        out.append(char(v->sequenceNumber | (v->carry << 5) | (v->adjusted << 6) | (v->invalid << 7)));
        break;
    }
    case Kind::EndOfInitialization: {
        const auto *v = std::get_if<QIecEndOfInitialization>(&payload);
        if (!v || v->cause > 127)
            return false;
        out.append(char(v->cause | (v->localParametersChanged << 7)));
        break;
    }
    case Kind::CounterInterrogation: {
        const auto *v = std::get_if<QIecCounterInterrogationCommand>(&payload);
        if (!v || v->request > 63 || quint8(v->freeze) > 3)
            return false;
        out.append(char(v->request | (quint8(v->freeze) << 6)));
        break;
    }
    case Kind::Read:
        return std::holds_alternative<QIecReadCommand>(payload);
    case Kind::ClockSynchronization:
        return std::holds_alternative<QIecClockSynchronizationCommand>(payload);
    case Kind::Test:
        if (!std::holds_alternative<QIecTestCommand>(payload))
            return false;
        appendNumber(out, 0x55aa, 2);
        break;
    case Kind::ResetProcess: {
        const auto *v = std::get_if<QIecResetProcessCommand>(&payload);
        if (!v)
            return false;
        out.append(char(v->qualifier));
        break;
    }
    case Kind::DelayAcquisition: {
        const auto *v = std::get_if<QIecDelayAcquisitionCommand>(&payload);
        if (!v || v->milliseconds > 59999)
            return false;
        appendNumber(out, v->milliseconds, 2);
        break;
    }
    case Kind::TimedTest: {
        const auto *v = std::get_if<QIecTimedTestCommand>(&payload);
        if (!v)
            return false;
        appendNumber(out, v->counter, 2);
        break;
    }
    case Kind::Interrogation: {
        const auto *v = std::get_if<QIecInterrogationCommand>(&payload);
        if (!v)
            return false;
        out.append(char(v->qualifier));
        break;
    }
    }
    return true;
}

quint32 readLength(const uchar *ptr)
{
    return readAddress(ptr, 3);
}

QIecCP56Time2a readCP56(const uchar *ptr)
{
    QIecCP56Time2a time;
    std::memcpy(time.bytes.data(), ptr, time.bytes.size());
    return time;
}

bool readPayload(const uchar *ptr, Kind kind, QIecInformationObject::Payload &payload)
{
    // C_RD_NA_1 ends immediately after the IOA.
    const quint8 first = kind == Kind::Read ? 0 : ptr[0];
    switch (kind) {
    case Kind::Single:
        if (first & 0x0e)
            return false;
        payload = QIecSinglePoint{bool(first & 1), quality(first & 0xf0)};
        break;
    case Kind::Double:
        if (first & 0x0c)
            return false;
        payload = QIecDoublePoint{QIecDoubleState(first & 3), quality(first & 0xf0)};
        break;
    case Kind::Normalized:
    case Kind::Scaled:
        if (ptr[2] & 0x0e)
            return false;
        if (kind == Kind::Normalized)
            payload = QIecNormalizedValue{qFromLittleEndian<qint16>(ptr), quality(ptr[2])};
        else
            payload = QIecScaledValue{qFromLittleEndian<qint16>(ptr), quality(ptr[2])};
        break;
    case Kind::NormalizedWithoutQuality:
        payload = QIecNormalizedValue{qFromLittleEndian<qint16>(ptr), {}};
        break;
    case Kind::Floating: {
        if (ptr[4] & 0x0e)
            return false;
        payload = QIecFloatValue{readFloat(ptr), quality(ptr[4])};
        break;
    }
    case Kind::Step:
        if (ptr[1] & 0x0e)
            return false;
        payload = QIecStepPosition{
            qint8((first & 0x3f) - (first & 0x40)), bool(first & 0x80), quality(ptr[1])};
        break;
    case Kind::BitString:
        if (ptr[4] & 0x0e)
            return false;
        payload = QIecBitString{qFromLittleEndian<quint32>(ptr), quality(ptr[4])};
        break;
    case Kind::PackedPoints:
        if (ptr[4] & 0x0e)
            return false;
        payload = QIecPackedSinglePoints{
            qFromLittleEndian<quint16>(ptr), qFromLittleEndian<quint16>(ptr + 2), quality(ptr[4])};
        break;
    case Kind::ProtectionEvent:
        if ((first & 4) || qFromLittleEndian<quint16>(ptr + 1) > 59999)
            return false;
        payload = QIecProtectionEvent{
            QIecDoubleState(first & 3), protectionQuality(first), qFromLittleEndian<quint16>(ptr + 1)};
        break;
    case Kind::ProtectionStart:
        if (first > 0x3f || (ptr[1] & 7) || qFromLittleEndian<quint16>(ptr + 2) > 59999)
            return false;
        payload = QIecProtectionStart{first, protectionQuality(ptr[1]), qFromLittleEndian<quint16>(ptr + 2)};
        break;
    case Kind::ProtectionOutput:
        if (first > 0x0f || (ptr[1] & 7) || qFromLittleEndian<quint16>(ptr + 2) > 59999)
            return false;
        payload = QIecProtectionOutput{first, protectionQuality(ptr[1]), qFromLittleEndian<quint16>(ptr + 2)};
        break;
    case Kind::Regulating:
        if ((first & 3) == 0 || (first & 3) == 3)
            return false;
        payload = QIecRegulatingCommand{
            QIecRegulatingCommand::Direction(first & 3), bool(first & 0x80), quint8((first >> 2) & 31)};
        break;
    case Kind::NormalizedSetpoint:
        payload = QIecNormalizedSetpoint{
            qFromLittleEndian<qint16>(ptr), bool(ptr[2] & 0x80), quint8(ptr[2] & 0x7f)};
        break;
    case Kind::ScaledSetpoint:
        payload = QIecScaledSetpoint{
            qFromLittleEndian<qint16>(ptr), bool(ptr[2] & 0x80), quint8(ptr[2] & 0x7f)};
        break;
    case Kind::FloatSetpoint:
        payload = QIecFloatSetpoint{readFloat(ptr), bool(ptr[4] & 0x80), quint8(ptr[4] & 0x7f)};
        break;
    case Kind::NormalizedParameter:
        payload = QIecNormalizedParameter{qFromLittleEndian<qint16>(ptr), ptr[2]};
        break;
    case Kind::ScaledParameter:
        payload = QIecScaledParameter{qFromLittleEndian<qint16>(ptr), ptr[2]};
        break;
    case Kind::FloatParameter:
        payload = QIecFloatParameter{readFloat(ptr), ptr[4]};
        break;
    case Kind::BitStringCommand:
        payload = QIecBitStringCommand{qFromLittleEndian<quint32>(ptr)};
        break;
    case Kind::ParameterActivation:
        payload = QIecParameterActivation{first};
        break;
    case Kind::FileReady:
        payload = QIecFileReady{qFromLittleEndian<quint16>(ptr), readLength(ptr + 2), ptr[5]};
        break;
    case Kind::SectionReady:
        payload = QIecSectionReady{qFromLittleEndian<quint16>(ptr), ptr[2], readLength(ptr + 3), ptr[6]};
        break;
    case Kind::Directory:
        payload = QIecDirectoryEntry{qFromLittleEndian<quint16>(ptr), readLength(ptr + 2), ptr[5]};
        break;
    case Kind::FileCall:
        payload = QIecFileCall{qFromLittleEndian<quint16>(ptr), ptr[2], ptr[3]};
        break;
    case Kind::FileAck:
        payload = QIecFileAck{qFromLittleEndian<quint16>(ptr), ptr[2], ptr[3]};
        break;
    case Kind::LastSection:
        payload = QIecLastSection{qFromLittleEndian<quint16>(ptr), ptr[2], ptr[3], ptr[4]};
        break;
    case Kind::FileSegment:
        payload = QIecFileSegment{
            qFromLittleEndian<quint16>(ptr), ptr[2], QByteArray(reinterpret_cast<const char *>(ptr + 4), ptr[3])};
        break;
    case Kind::QueryLog:
        payload = QIecQueryLog{qFromLittleEndian<quint16>(ptr), readCP56(ptr + 2), readCP56(ptr + 9)};
        break;
    case Kind::SingleCommand:
        if (first & 2)
            return false;
        payload = QIecSingleCommand{bool(first & 1), bool(first & 0x80), quint8((first >> 2) & 31)};
        break;
    case Kind::DoubleCommand:
        if ((first & 3) == 0 || (first & 3) == 3)
            return false;
        payload = QIecDoubleCommand{QIecDoubleCommandState(first & 3), bool(first & 0x80),
                                    quint8((first >> 2) & 31)};
        break;
    case Kind::Read:
        payload = QIecReadCommand{};
        break;
    case Kind::ClockSynchronization:
        payload = QIecClockSynchronizationCommand{};
        break;
    case Kind::IntegratedTotal:
        payload = QIecIntegratedTotal{qFromLittleEndian<qint32>(ptr), quint8(ptr[4] & 31),
                                      bool(ptr[4] & 0x20), bool(ptr[4] & 0x40), bool(ptr[4] & 0x80)};
        break;
    case Kind::EndOfInitialization:
        payload = QIecEndOfInitialization{quint8(first & 0x7f), bool(first & 0x80)};
        break;
    case Kind::CounterInterrogation:
        payload = QIecCounterInterrogationCommand{quint8(first & 63),
            QIecCounterInterrogationCommand::Freeze(first >> 6)};
        break;
    case Kind::Test:
        if (qFromLittleEndian<quint16>(ptr) != 0x55aa)
            return false;
        payload = QIecTestCommand{};
        break;
    case Kind::ResetProcess:
        payload = QIecResetProcessCommand{first};
        break;
    case Kind::DelayAcquisition: {
        const auto milliseconds = qFromLittleEndian<quint16>(ptr);
        if (milliseconds > 59999)
            return false;
        payload = QIecDelayAcquisitionCommand{milliseconds};
        break;
    }
    case Kind::TimedTest:
        payload = QIecTimedTestCommand{qFromLittleEndian<quint16>(ptr)};
        break;
    case Kind::Interrogation:
        payload = QIecInterrogationCommand{first};
        break;
    }
    return true;
}

bool writeTime(QByteArray &out, const QIecInformationObject::Timestamp &time, int size)
{
    if (!size)
        return std::holds_alternative<std::monostate>(time);
    if (size == 3) {
        const auto *t = std::get_if<QIecCP24Time2a>(&time);
        if (!t)
            return false;
        out.append(reinterpret_cast<const char *>(t->bytes.data()), size);
    } else {
        const auto *t = std::get_if<QIecCP56Time2a>(&time);
        if (!t)
            return false;
        out.append(reinterpret_cast<const char *>(t->bytes.data()), size);
    }
    return true;
}
} // namespace

std::optional<QByteArray> QIecAsduCodec::encode(const QIecAsdu &asdu,
                                               const QIecApplicationParameters &p,
                                               QString *error) const
{
    if (error)
        error->clear();
    if (!p.isValid())
        return fail(error, QStringLiteral("Invalid application parameters"));
    const auto *format = formatFor(asdu.typeId);
    if (!format)
        return fail(error, QStringLiteral("Unsupported ASDU type %1").arg(asdu.typeId));
    const auto size = fixedWireSize(*format, p, asdu.objects.size(), asdu.sequence, error);
    if (!size)
        return std::nullopt;

    int totalSize = *size;
    if (format->kind == Kind::FileSegment) {
        const auto *segment = std::get_if<QIecFileSegment>(&asdu.objects.first().payload);
        if (!segment || segment->data.size() > p.maxAsduSize - *size)
            return fail(error, QStringLiteral("Invalid or oversized file segment"));
        totalSize += int(segment->data.size());
    }

    const auto &cause = asdu.cause;
    if (cause.code > 63 || (p.causeOfTransmissionSize == 1 && cause.originatorAddress))
        return fail(error, QStringLiteral("Cause or originator does not fit COT"));
    if (!fits(asdu.commonAddress, p.commonAddressSize))
        return fail(error, QStringLiteral("Common address out of range"));

    QByteArray out;
    out.reserve(totalSize);
    out.append(char(asdu.typeId));
    out.append(char(asdu.objects.size() | (asdu.sequence << 7)));
    out.append(char(cause.code | (cause.negative << 6) | (cause.test << 7)));
    if (p.causeOfTransmissionSize == 2)
        out.append(char(cause.originatorAddress));
    appendNumber(out, asdu.commonAddress, p.commonAddressSize);

    for (qsizetype i = 0; i < asdu.objects.size(); ++i) {
        const auto &object = asdu.objects.at(i);
        if (!fits(object.address, p.informationObjectAddressSize)
            || (format->requiresZeroAddress() && object.address != 0))
            return fail(error, QStringLiteral("Invalid address at object %1").arg(i));
        if (!asdu.sequence || i == 0)
            appendNumber(out, object.address, p.informationObjectAddressSize);
        else if (object.address != asdu.objects.at(i - 1).address + 1)
            return fail(error, QStringLiteral("Nonconsecutive address at object %1").arg(i));

        if (!writePayload(out, format->kind, object.payload))
            return fail(error, QStringLiteral("Invalid payload at object %1").arg(i));
        if (!writeTime(out, object.timestamp, format->timeSize))
            return fail(error, QStringLiteral("Wrong timestamp type at object %1").arg(i));
    }
    Q_ASSERT(out.size() == totalSize);
    return out;
}

std::optional<QIecAsdu> QIecAsduCodec::decode(QByteArrayView data,
                                             const QIecApplicationParameters &p,
                                             QString *error) const
{
    if (error)
        error->clear();
    if (!p.isValid())
        return fail(error, QStringLiteral("Invalid application parameters"));
    if (data.size() < headerSize(p))
        return fail(error, QStringLiteral("Truncated ASDU header"));

    const auto *begin = reinterpret_cast<const uchar *>(data.data());
    const auto *ptr = begin;
    QIecAsdu asdu;
    asdu.typeId = *ptr++;
    const auto *format = formatFor(asdu.typeId);
    if (!format)
        return fail(error, QStringLiteral("Unsupported ASDU type %1").arg(asdu.typeId));
    const quint8 vsq = *ptr++;
    asdu.sequence = vsq & 0x80;
    const int count = vsq & 0x7f;

    // Check fixed fields before accessing the segment length (LOS).
    const auto size = fixedWireSize(*format, p, count, asdu.sequence, error);
    if (!size)
        return std::nullopt;
    if (data.size() > p.maxAsduSize)
        return fail(error, QStringLiteral("ASDU exceeds configured size limit"));
    int segmentSize = 0;
    if (format->kind == Kind::FileSegment && data.size() >= *size)
        segmentSize = quint8(data.at(*size - 1));
    if (data.size() != *size + segmentSize)
        return fail(error, QStringLiteral("Expected %1 ASDU bytes, got %2")
                               .arg(*size + segmentSize).arg(data.size()));

    const quint8 cause = *ptr++;
    asdu.cause.code = cause & 0x3f;
    asdu.cause.negative = cause & 0x40;
    asdu.cause.test = cause & 0x80;
    if (p.causeOfTransmissionSize == 2)
        asdu.cause.originatorAddress = *ptr++;
    asdu.commonAddress = quint16(readAddress(ptr, p.commonAddressSize));

    asdu.objects.reserve(count);
    for (int i = 0; i < count; ++i) {
        QIecInformationObject object;
        if (!asdu.sequence || i == 0)
            object.address = readAddress(ptr, p.informationObjectAddressSize);
        else
            object.address = asdu.objects.constLast().address + 1;
        if (!fits(object.address, p.informationObjectAddressSize)
            || (format->requiresZeroAddress() && object.address != 0))
            return fail(error, QStringLiteral("Invalid address at object %1").arg(i));

        if (!readPayload(ptr, format->kind, object.payload))
            return fail(error, QStringLiteral("Invalid payload at object %1").arg(i));
        ptr += format->payloadSize + segmentSize;
        if (format->timeSize == 3)
            std::memcpy(object.timestamp.emplace<QIecCP24Time2a>().bytes.data(), ptr, 3);
        else if (format->timeSize == 7)
            object.timestamp = readCP56(ptr);
        ptr += format->timeSize;
        asdu.objects.append(object);
    }
    Q_ASSERT(ptr == begin + data.size());
    return asdu;
}
