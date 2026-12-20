// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiectypes.h"
#include <QtCore/QByteArray>
#include <variant>

enum class QIecDoubleState : quint8 { Intermediate, Off, On, Indeterminate };
enum class QIecDoubleCommandState : quint8 { Off = 1, On = 2 };

struct QIecSinglePoint { bool value = false; QIecQuality quality; };
struct QIecDoublePoint { QIecDoubleState value = QIecDoubleState::Intermediate; QIecQuality quality; };
struct QIecScaledValue { qint16 value = 0; QIecQuality quality; };
struct QIecNormalizedValue { qint16 rawValue = 0; QIecQuality quality; };
struct QIecFloatValue { float value = 0; QIecQuality quality; };

struct QIecSingleCommand
{
    bool value = false;
    bool select = false;
    quint8 qualifier = 0;
};

struct QIecDoubleCommand
{
    QIecDoubleCommandState value = QIecDoubleCommandState::Off;
    bool select = false;
    quint8 qualifier = 0;
};

struct QIecInterrogationCommand { quint8 qualifier = QIecQualifierOfInterrogation::Station; };

struct QIecIntegratedTotal
{
    qint32 value = 0;
    quint8 sequenceNumber = 0;
    bool carry = false;
    bool adjusted = false;
    bool invalid = false;
};

struct QIecEndOfInitialization
{
    quint8 cause = 0;
    bool localParametersChanged = false;
};

struct QIecCounterInterrogationCommand
{
    enum class Freeze : quint8 { Read, FreezeWithoutReset, FreezeWithReset, Reset };
    quint8 request = 5; // Groups 1–4 or general request (5).
    Freeze freeze = Freeze::Read;
};

struct QIecReadCommand {};
struct QIecClockSynchronizationCommand {};
struct QIecTestCommand {};
struct QIecResetProcessCommand { quint8 qualifier = 1; };
struct QIecDelayAcquisitionCommand { quint16 milliseconds = 0; };
struct QIecTimedTestCommand { quint16 counter = 0; };

struct QIecStepPosition
{
    qint8 value = 0; // -64 ... 63
    bool transient = false;
    QIecQuality quality;
};

struct QIecBitString { quint32 value = 0; QIecQuality quality; };
struct QIecPackedSinglePoints { quint16 status = 0; quint16 changes = 0; QIecQuality quality; };

struct QIecProtectionQuality
{
    bool elapsedTimeInvalid = false;
    bool blocked = false;
    bool substituted = false;
    bool notTopical = false;
    bool invalid = false;
};

struct QIecProtectionEvent
{
    QIecDoubleState state = QIecDoubleState::Intermediate;
    QIecProtectionQuality quality;
    quint16 elapsedMs = 0;
};

struct QIecProtectionStart
{
    quint8 events = 0; // SPE bits 0–5
    QIecProtectionQuality quality;
    quint16 relayDurationMs = 0;
};

struct QIecProtectionOutput
{
    quint8 circuits = 0; // OCI bits 0–3
    QIecProtectionQuality quality;
    quint16 operatingMs = 0;
};

struct QIecRegulatingCommand
{
    enum class Direction : quint8 { Lower = 1, Higher = 2 };
    Direction direction = Direction::Lower;
    bool select = false;
    quint8 qualifier = 0;
};

struct QIecNormalizedSetpoint { qint16 rawValue = 0; bool select = false; quint8 qualifier = 0; };
struct QIecScaledSetpoint { qint16 value = 0; bool select = false; quint8 qualifier = 0; };
struct QIecFloatSetpoint { float value = 0; bool select = false; quint8 qualifier = 0; };
struct QIecBitStringCommand { quint32 value = 0; };

// Parameter qualifiers retain all QPM or QPA bits.
struct QIecNormalizedParameter { qint16 rawValue = 0; quint8 qualifier = 0; };
struct QIecScaledParameter { qint16 value = 0; quint8 qualifier = 0; };
struct QIecFloatParameter { float value = 0; quint8 qualifier = 0; };
struct QIecParameterActivation { quint8 qualifier = 0; };

// File lengths are 24-bit values. File qualifiers include their status bits.
struct QIecFileReady { quint16 file = 0; quint32 length = 0; quint8 qualifier = 0; };
struct QIecSectionReady
{
    quint16 file = 0;
    quint8 section = 0;
    quint32 length = 0;
    quint8 qualifier = 0;
};
struct QIecFileCall { quint16 file = 0; quint8 section = 0; quint8 qualifier = 0; };
struct QIecLastSection
{
    quint16 file = 0;
    quint8 section = 0;
    quint8 qualifier = 0;
    quint8 checksum = 0;
};
struct QIecFileAck { quint16 file = 0; quint8 section = 0; quint8 qualifier = 0; };
struct QIecFileSegment { quint16 file = 0; quint8 section = 0; QByteArray data; };
// The directory entry's creation time is carried in QIecInformationObject::timestamp.
struct QIecDirectoryEntry { quint16 file = 0; quint32 length = 0; quint8 status = 0; };
struct QIecQueryLog { quint16 file = 0; QIecCP56Time2a start; QIecCP56Time2a end; };

struct QIecInformationObject
{
    using Payload = std::variant<QIecSinglePoint, QIecDoublePoint, QIecScaledValue,
                                 QIecNormalizedValue, QIecFloatValue, QIecSingleCommand,
                                 QIecDoubleCommand, QIecInterrogationCommand,
                                 QIecIntegratedTotal, QIecEndOfInitialization,
                                 QIecCounterInterrogationCommand, QIecReadCommand,
                                 QIecClockSynchronizationCommand, QIecTestCommand,
                                 QIecResetProcessCommand, QIecDelayAcquisitionCommand,
                                 QIecTimedTestCommand,
                                 QIecStepPosition, QIecBitString,
                                 QIecPackedSinglePoints, QIecProtectionEvent,
                                 QIecProtectionStart, QIecProtectionOutput,
                                 QIecRegulatingCommand, QIecNormalizedSetpoint,
                                 QIecScaledSetpoint, QIecFloatSetpoint,
                                 QIecBitStringCommand, QIecNormalizedParameter,
                                 QIecScaledParameter, QIecFloatParameter,
                                 QIecParameterActivation, QIecFileReady,
                                 QIecSectionReady, QIecFileCall,
                                 QIecLastSection, QIecFileAck,
                                 QIecFileSegment, QIecDirectoryEntry,
                                 QIecQueryLog>;
    using Timestamp = std::variant<std::monostate, QIecCP24Time2a, QIecCP56Time2a>;

    quint32 address = 0;
    Payload payload;
    Timestamp timestamp;
};
