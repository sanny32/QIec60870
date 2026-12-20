// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasduvalidator.h>
#include <QtIec60870Core/qiecasducodec.h>
#include "qiecasduformat_p.h"
#include <type_traits>

namespace {
using Direction = QIecAsduValidator::Direction;
using Profile = QIecAsduValidator::Profile;
using C = QIecCause;

bool isError(quint8 cause)
{
    return cause >= C::UnknownTypeId && cause <= C::UnknownInformationObjectAddress;
}

bool validCause(quint8 type, quint8 cause)
{
    const bool interrogated = cause >= C::InterrogatedByStation && cause <= C::InterrogatedByGroup16;
    const bool event = cause == C::Spontaneous || cause == C::Request;
    const bool returned = cause == C::ReturnRemote || cause == C::ReturnLocal;
    const bool activation = cause == C::Activation || cause == C::ActivationConfirmation;
    const bool deactivation = cause == C::Deactivation || cause == C::DeactivationConfirmation;
    switch (type) {
    case 1: case 3: case 5: case 20:
        return event || returned || interrogated || cause == C::BackgroundScan;
    case 2: case 4: case 6: case 30: case 31: case 32:
        return event || returned;
    case 7:
        return event || interrogated || cause == C::BackgroundScan;
    case 8: case 10: case 12: case 14: case 33: case 34: case 35: case 36:
        return event;
    case 9: case 11: case 13: case 21:
        return event || interrogated || cause == C::BackgroundScan || cause == C::Periodic;
    case 15: case 16: case 37:
        return cause == C::Spontaneous || (cause >= C::CounterGeneral && cause <= C::CounterGroup4);
    case 17: case 18: case 19: case 38: case 39: case 40:
        return cause == C::Spontaneous;
    case 70:
        return cause == C::Initialized;
    case 100: case 101:
        return activation || deactivation || cause == C::ActivationTermination;
    case 102:
        return cause == C::Request;
    case 103: case 106:
        return activation || cause == C::Spontaneous;
    case 104: case 105: case 107:
        return activation;
    case 110: case 111: case 112:
        return activation || interrogated;
    case 113:
        return activation || deactivation;
    case 120: case 121: case 123: case 124: case 125:
        return cause == C::FileTransfer;
    case 122: case 127:
        return cause == C::FileTransfer || cause == C::Request;
    case 126:
        return event;
    default:
        return ((type >= 45 && type <= 51) || (type >= 58 && type <= 64))
            && (activation || deactivation || cause == C::ActivationTermination);
    }
}

Direction directionFor(quint8 type, quint8 cause)
{
    if (isError(cause))
        return Direction::Monitor;
    if (type >= 120 && type <= 125 && cause == C::FileTransfer)
        return Direction::Any; // Files may be sent in either direction.
    if (type == 102 || type == 122 || type == 127 || (type == 106 && cause == C::Spontaneous)
        || cause == C::Activation || cause == C::Deactivation)
        return Direction::Control;
    return Direction::Monitor;
}

bool validQualifier(const QIecInformationObject::Payload &payload)
{
    return std::visit([](const auto &v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, QIecSingleCommand> || std::is_same_v<T, QIecDoubleCommand>
                      || std::is_same_v<T, QIecRegulatingCommand>)
            return v.qualifier <= QIecQualifierOfCommand::Persistent;
        if constexpr (std::is_same_v<T, QIecNormalizedSetpoint> || std::is_same_v<T, QIecScaledSetpoint>
                      || std::is_same_v<T, QIecFloatSetpoint>)
            return v.qualifier == 0;
        if constexpr (std::is_same_v<T, QIecInterrogationCommand>)
            return v.qualifier >= 20 && v.qualifier <= 36;
        if constexpr (std::is_same_v<T, QIecCounterInterrogationCommand>)
            return v.request >= 1 && v.request <= 5;
        if constexpr (std::is_same_v<T, QIecEndOfInitialization>)
            return v.cause <= 2;
        if constexpr (std::is_same_v<T, QIecResetProcessCommand>)
            return v.qualifier == 1 || v.qualifier == 2;
        if constexpr (std::is_same_v<T, QIecNormalizedParameter> || std::is_same_v<T, QIecScaledParameter>
                      || std::is_same_v<T, QIecFloatParameter>)
            return (v.qualifier & 63) >= 1 && (v.qualifier & 63) <= 4;
        if constexpr (std::is_same_v<T, QIecParameterActivation>)
            return v.qualifier >= 1 && v.qualifier <= 3;
        if constexpr (std::is_same_v<T, QIecFileReady> || std::is_same_v<T, QIecSectionReady>)
            return (v.qualifier & 0x7f) == 0;
        if constexpr (std::is_same_v<T, QIecFileCall>)
            return (v.qualifier & 15) <= 7 && (v.qualifier >> 4) <= 5;
        if constexpr (std::is_same_v<T, QIecLastSection>)
            return v.qualifier >= 1 && v.qualifier <= 4;
        if constexpr (std::is_same_v<T, QIecFileAck>) {
            const int code = v.qualifier & 15;
            const int reason = v.qualifier >> 4;
            return code >= 1 && code <= 4 && reason <= 5 && (!reason || code == 2 || code == 4);
        }
        return true;
    }, payload);
}
} // namespace

bool QIecAsduValidator::validate(const QIecAsdu &a, QString *error) const
{
    const auto reject = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    const auto &p = parameters;
    if (!QIecAsduCodec{}.encode(a, p, error))
        return false;

    const quint8 t = a.typeId;
    const quint8 c = a.cause.code;
    const auto *format = QIecPrivate::formatFor(t);
    Q_ASSERT(format); // Successful encoding guarantees a known type.
    if (profile == Profile::Iec104 && (p.causeOfTransmissionSize != 2 || p.commonAddressSize != 2
        || p.informationObjectAddressSize != 3 || p.maxAsduSize > 249))
        return reject(QStringLiteral("IEC 104 requires COT/CA/IOA widths 2/2/3 and at most 249 bytes"));

    const auto actual = directionFor(t, c);
    if (direction != Direction::Any && actual != Direction::Any && actual != direction)
        return reject(QStringLiteral("Wrong ASDU direction"));
    // Negative error replies echo the offending fields, including invalid addresses.
    if (isError(c)) {
        if (!a.cause.negative)
            return reject(QStringLiteral("Error reply requires P/N"));
        return true;
    }
    if (profile == Profile::Iec104 && (format->timeSize == 3 || t == 104 || t == 106))
        return reject(QStringLiteral("Type not supported by IEC 104"));
    if (profile == Profile::Iec101 && ((t >= 58 && t <= 64) || t == 107))
        return reject(QStringLiteral("Time-tagged command outside the base IEC 101 profile"));
    if (!validCause(t, c))
        return reject(QStringLiteral("Invalid COT %1 for %2").arg(c).arg(QIec::toString(a.type())));
    if (a.cause.negative && c != C::ActivationConfirmation && c != C::DeactivationConfirmation)
        return reject(QStringLiteral("Unexpected negative flag"));
    const quint16 global = p.commonAddressSize == 1 ? 0xff : 0xffff;
    if (!a.commonAddress || (a.commonAddress == global && (actual != Direction::Control
        || (t != 100 && t != 101 && t != 103 && t != 105))))
        return reject(QStringLiteral("Invalid common or broadcast address"));

    for (const auto &object : a.objects) {
        if (!validQualifier(object.payload))
            return reject(QStringLiteral("Invalid qualifier at IOA %1").arg(object.address));
        if (const auto *v = std::get_if<QIecParameterActivation>(&object.payload)) {
            if ((v->qualifier == 1) != (object.address == 0))
                return reject(QStringLiteral("Invalid parameter activation address"));
        }
        if (const auto *time = std::get_if<QIecCP24Time2a>(&object.timestamp)) {
            if (!time->hasValidFields())
                return reject(QStringLiteral("Malformed CP24Time2a"));
        }
        if (const auto *time = std::get_if<QIecCP56Time2a>(&object.timestamp)) {
            if (!time->hasValidFields() || (actual == Direction::Control && time->isInvalid()))
                return reject(QStringLiteral("Invalid CP56Time2a"));
            // Clock synchronization sets the reference clock and must not depend on it.
            if (maxCommandAgeMs && actual == Direction::Control && t != 103
                && !time->isFresh(referenceTime, *maxCommandAgeMs, futureToleranceMs))
                return reject(QStringLiteral("Command outside time window or missing reference clock"));
        }
        if (const auto *query = std::get_if<QIecQueryLog>(&object.payload)) {
            if (!query->start.isValid() || !query->end.isValid()
                || query->start.toDateTime() > query->end.toDateTime())
                return reject(QStringLiteral("Invalid archive query interval"));
        }
    }
    return true;
}
