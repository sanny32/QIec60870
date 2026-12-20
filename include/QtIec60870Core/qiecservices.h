#pragma once

#include "qiecasdu.h"

namespace QIecServices
{
QIecAsdu generalInterrogation(quint16 commonAddress, quint8 originatorAddress = 0);
}
