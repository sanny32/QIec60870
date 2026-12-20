// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QtGlobal>

struct QIecApplicationParameters
{
    quint8 causeOfTransmissionSize = 2;
    quint8 commonAddressSize = 2;
    quint8 informationObjectAddressSize = 3;
    quint16 maxAsduSize = 249; // IEC 104 default. For IEC 101 use the link's payload limit.

    constexpr bool isValid() const noexcept
    {
        return causeOfTransmissionSize >= 1 && causeOfTransmissionSize <= 2
            && commonAddressSize >= 1 && commonAddressSize <= 2
            && informationObjectAddressSize >= 1 && informationObjectAddressSize <= 3
            && maxAsduSize > 0 && maxAsduSize <= 254;
    }
};
