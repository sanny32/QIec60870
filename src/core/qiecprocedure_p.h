// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecasduvalidator.h>
#include <type_traits>

namespace QIecPrivate {
inline bool readsCounters(const QIecAsdu &a)
{
    if (a.typeId != QIecTypeId::C_CI_NA_1 || a.objects.size() != 1)
        return false;
    const auto *cmd = std::get_if<QIecCounterInterrogationCommand>(&a.objects.first().payload);
    return cmd && cmd->freeze == QIecCounterInterrogationCommand::Freeze::Read;
}

inline quint8 parameterKind(const QIecInformationObject::Payload &payload)
{
    return std::visit([](const auto &v) -> quint8 {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, QIecNormalizedParameter> || std::is_same_v<T, QIecScaledParameter>
                      || std::is_same_v<T, QIecFloatParameter>)
            return v.qualifier & 0x3f;
        return 0;
    }, payload);
}

inline bool isCommand(quint8 t)
{
    return (t >= 45 && t <= 51) || (t >= 58 && t <= 64);
}

template<class T>
constexpr bool hasSelect = std::is_same_v<T, QIecSingleCommand> || std::is_same_v<T, QIecDoubleCommand>
    || std::is_same_v<T, QIecRegulatingCommand> || std::is_same_v<T, QIecScaledSetpoint>
    || std::is_same_v<T, QIecNormalizedSetpoint> || std::is_same_v<T, QIecFloatSetpoint>;

inline bool setSelect(QIecAsdu &a, bool select)
{
    if (!isCommand(a.typeId) || a.objects.size() != 1)
        return false;
    return std::visit([select](auto &v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (hasSelect<T>) {
            v.select = select;
            return true;
        }
        return !select && std::is_same_v<T, QIecBitStringCommand>;
    }, a.objects.first().payload);
}

inline bool isSelect(const QIecAsdu &a)
{
    if (!isCommand(a.typeId) || a.objects.size() != 1)
        return false;
    return std::visit([](const auto &v) {
        if constexpr (hasSelect<std::decay_t<decltype(v)>>)
            return v.select;
        return false;
    }, a.objects.first().payload);
}

// Session validators use a live clock in the configured time zone.
inline bool validControl(const QIecAsdu &a, QIecAsduValidator validator, QString *error = nullptr)
{
    validator.direction = QIecAsduValidator::Direction::Control;
    if (validator.maxCommandAgeMs) {
        const auto zone = validator.referenceTime.isValid() ? validator.referenceTime.timeZone()
                                                            : QTimeZone::utc();
        validator.referenceTime = QDateTime::currentDateTimeUtc().toTimeZone(zone);
    }
    return validator.validate(a, error);
}

// Compare wire values (including float bit patterns) while retaining originator and test bit.
inline bool echoes(const QIecAsdu &request, QIecAsdu reply, const QIecApplicationParameters &p)
{
    reply.cause.code = request.cause.code;
    reply.cause.negative = request.cause.negative;
    const QIecAsduCodec codec;
    const auto expected = codec.encode(request, p);
    return expected && codec.encode(reply, p) == expected;
}

inline bool broadcast(quint16 address, const QIecApplicationParameters &p)
{
    return address == (p.commonAddressSize == 1 ? 0xff : 0xffff);
}
} // namespace QIecPrivate
