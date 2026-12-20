// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QtGlobal>
#include <chrono>

struct QIec104ConnectionParameters
{
    quint16 k = 12;
    quint16 w = 8;
    std::chrono::seconds t0{30};
    std::chrono::seconds t1{15};
    std::chrono::seconds t2{10};
    std::chrono::seconds t3{20};
};
