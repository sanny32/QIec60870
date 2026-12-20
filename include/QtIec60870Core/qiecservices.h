// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecasdu.h"

namespace QIecServices
{
QIecAsdu generalInterrogation(quint16 commonAddress, quint8 originatorAddress = 0);
QIecAsdu counterInterrogation(quint16 commonAddress, QIecCounterInterrogationCommand command = {},
                              quint8 originatorAddress = 0);
QIecAsdu read(quint16 commonAddress, quint32 objectAddress, quint8 originatorAddress = 0);
QIecAsdu synchronizeClock(quint16 commonAddress, QIecCP56Time2a time, quint8 originatorAddress = 0);
QIecAsdu test(quint16 commonAddress, quint8 originatorAddress = 0);
QIecAsdu resetProcess(quint16 commonAddress, quint8 qualifier = 1, quint8 originatorAddress = 0);
QIecAsdu delayAcquisition(quint16 commonAddress, quint16 milliseconds, quint8 originatorAddress = 0);
QIecAsdu timedTest(quint16 commonAddress, quint16 counter, QIecCP56Time2a time,
                   quint8 originatorAddress = 0);
QIecAsdu endOfInitialization(quint16 commonAddress, QIecEndOfInitialization info = {},
                             quint8 originatorAddress = 0);
}
