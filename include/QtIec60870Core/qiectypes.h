// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QtGlobal>
#include <array>

struct QIecQuality
{
    bool overflow = false;
    bool blocked = false;
    bool substituted = false;
    bool notTopical = false;
    bool invalid = false;
};

struct QIecCP24Time2a
{
    std::array<quint8, 3> bytes{};
};

struct QIecCP56Time2a
{
    std::array<quint8, 7> bytes{};
};

struct QIecCauseOfTransmission
{
    quint8 code = 0;
    quint8 originatorAddress = 0;
    bool negative = false;
    bool test = false;
};
