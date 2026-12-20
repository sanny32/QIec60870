// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecservices.h>

namespace {
constexpr quint8 initialized = 4;
constexpr quint8 request = 5;
constexpr quint8 activation = 6;
}

namespace QIecServices
{
QIecAsdu generalInterrogation(quint16 commonAddress, quint8 originatorAddress)
{
    return {100, {activation, originatorAddress}, commonAddress, false,
            {{0, QIecInterrogationCommand{}, {}}}};
}

QIecAsdu counterInterrogation(quint16 commonAddress, QIecCounterInterrogationCommand command,
                              quint8 originatorAddress)
{
    return {101, {activation, originatorAddress}, commonAddress, false, {{0, command, {}}}};
}

QIecAsdu read(quint16 commonAddress, quint32 objectAddress, quint8 originatorAddress)
{
    return {102, {request, originatorAddress}, commonAddress, false,
            {{objectAddress, QIecReadCommand{}, {}}}};
}

QIecAsdu synchronizeClock(quint16 commonAddress, QIecCP56Time2a time, quint8 originatorAddress)
{
    return {103, {activation, originatorAddress}, commonAddress, false,
            {{0, QIecClockSynchronizationCommand{}, time}}};
}

QIecAsdu test(quint16 commonAddress, quint8 originatorAddress)
{
    return {104, {activation, originatorAddress}, commonAddress, false, {{0, QIecTestCommand{}, {}}}};
}

QIecAsdu resetProcess(quint16 commonAddress, quint8 qualifier, quint8 originatorAddress)
{
    return {105, {activation, originatorAddress}, commonAddress, false,
            {{0, QIecResetProcessCommand{qualifier}, {}}}};
}

QIecAsdu delayAcquisition(quint16 commonAddress, quint16 milliseconds, quint8 originatorAddress)
{
    return {106, {activation, originatorAddress}, commonAddress, false,
            {{0, QIecDelayAcquisitionCommand{milliseconds}, {}}}};
}

QIecAsdu timedTest(quint16 commonAddress, quint16 counter, QIecCP56Time2a time,
                   quint8 originatorAddress)
{
    return {107, {activation, originatorAddress}, commonAddress, false,
            {{0, QIecTimedTestCommand{counter}, time}}};
}

QIecAsdu endOfInitialization(quint16 commonAddress, QIecEndOfInitialization info,
                             quint8 originatorAddress)
{
    return {70, {initialized, originatorAddress}, commonAddress, false, {{0, info, {}}}};
}
} // namespace QIecServices
