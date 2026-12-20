#pragma once

#include <QtCore/QtGlobal>

struct QIecApplicationParameters
{
    quint8 causeOfTransmissionSize = 2;
    quint8 commonAddressSize = 2;
    quint8 informationObjectAddressSize = 3;

    constexpr bool isValid() const noexcept
    {
        return causeOfTransmissionSize >= 1 && causeOfTransmissionSize <= 2
            && commonAddressSize >= 1 && commonAddressSize <= 2
            && informationObjectAddressSize >= 1 && informationObjectAddressSize <= 3;
    }
};
