// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QtGlobal>
#include "qiecenums.h"
#include "qiectime.h"

struct QIecQuality
{
    bool overflow = false;
    bool blocked = false;
    bool substituted = false;
    bool notTopical = false;
    bool invalid = false;
};

struct QIecCauseOfTransmission
{
    QIecCause value() const { return QIecCause(code); }

    quint8 code = 0;
    quint8 originatorAddress = 0;
    bool negative = false;
    bool test = false;
};
