// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec101parameters.h"
#include <QtIec60870Core/qiecendpoint.h>

class QIec101Master : public QIecEndpoint
{
    Q_OBJECT

public:
    using QIecEndpoint::QIecEndpoint;

    virtual void open(const QIec101Parameters &parameters) = 0;
};
