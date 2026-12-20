// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecinformationobject.h"
#include <QtCore/QList>
#include <QtCore/QMetaType>

struct QIecAsdu
{
    QIecTypeId type() const { return QIecTypeId(typeId); }

    quint8 typeId = 0;
    QIecCauseOfTransmission cause;
    quint16 commonAddress = 0;
    bool sequence = false;
    QList<QIecInformationObject> objects;
};

Q_DECLARE_METATYPE(QIecAsdu)
