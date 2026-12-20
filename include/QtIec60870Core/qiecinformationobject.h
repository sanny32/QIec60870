// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiectypes.h"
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

struct QIecInterrogationCommand { quint8 qualifier = 20; };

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

struct QIecInformationObject
{
    using Payload = std::variant<QIecSinglePoint, QIecDoublePoint, QIecScaledValue,
                                 QIecNormalizedValue, QIecFloatValue, QIecSingleCommand,
                                 QIecDoubleCommand, QIecInterrogationCommand,
                                 QIecIntegratedTotal, QIecEndOfInitialization,
                                 QIecCounterInterrogationCommand, QIecReadCommand,
                                 QIecClockSynchronizationCommand, QIecTestCommand,
                                 QIecResetProcessCommand, QIecDelayAcquisitionCommand,
                                 QIecTimedTestCommand>;
    using Timestamp = std::variant<std::monostate, QIecCP24Time2a, QIecCP56Time2a>;

    quint32 address = 0;
    Payload payload;
    Timestamp timestamp;
};
