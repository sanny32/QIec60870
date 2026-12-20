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

struct QIecInformationObject
{
    using Payload = std::variant<QIecSinglePoint, QIecDoublePoint, QIecScaledValue,
                                 QIecNormalizedValue, QIecFloatValue, QIecSingleCommand,
                                 QIecDoubleCommand, QIecInterrogationCommand>;
    using Timestamp = std::variant<std::monostate, QIecCP24Time2a, QIecCP56Time2a>;

    quint32 address = 0;
    Payload payload;
    Timestamp timestamp;
};
