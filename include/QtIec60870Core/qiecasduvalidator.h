// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"

// Optional semantic checks for the standard profiles. The codec remains usable
// independently for diagnostics and vendor-specific qualifier values.
class QIecAsduValidator
{
public:
    enum class Profile { Common, Iec101, Iec104 };
    enum class Direction { Any, Control, Monitor };

    QIecApplicationParameters parameters;
    Profile profile = Profile::Common;
    Direction direction = Direction::Any;

    // Set both fields to enforce a time window in the reference clock's zone.
    std::optional<qint64> maxCommandAgeMs;
    QDateTime referenceTime;
    qint64 futureToleranceMs = 0;

    bool validate(const QIecAsdu &asdu, QString *error = nullptr) const;
};
