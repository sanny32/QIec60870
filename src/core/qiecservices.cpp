// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecservices.h>

namespace QIecServices
{
QIecAsdu generalInterrogation(quint16 commonAddress, quint8 originatorAddress)
{
    return {QIecTypeId::C_IC_NA_1, {QIecCause::Activation, originatorAddress}, commonAddress, false,
            {{0, QIecInterrogationCommand{}, {}}}};
}

QIecAsdu counterInterrogation(quint16 commonAddress, QIecCounterInterrogationCommand command,
                              quint8 originatorAddress)
{
    return {QIecTypeId::C_CI_NA_1, {QIecCause::Activation, originatorAddress}, commonAddress, false,
            {{0, command, {}}}};
}

QIecAsdu read(quint16 commonAddress, quint32 objectAddress, quint8 originatorAddress)
{
    return {QIecTypeId::C_RD_NA_1, {QIecCause::Request, originatorAddress}, commonAddress, false,
            {{objectAddress, QIecReadCommand{}, {}}}};
}

QIecAsdu synchronizeClock(quint16 commonAddress, QIecCP56Time2a time, quint8 originatorAddress)
{
    return {QIecTypeId::C_CS_NA_1, {QIecCause::Activation, originatorAddress}, commonAddress, false,
            {{0, QIecClockSynchronizationCommand{}, time}}};
}

QIecAsdu test(quint16 commonAddress, quint8 originatorAddress)
{
    return {QIecTypeId::C_TS_NA_1, {QIecCause::Activation, originatorAddress}, commonAddress, false,
            {{0, QIecTestCommand{}, {}}}};
}

QIecAsdu resetProcess(quint16 commonAddress, quint8 qualifier, quint8 originatorAddress)
{
    return {QIecTypeId::C_RP_NA_1, {QIecCause::Activation, originatorAddress}, commonAddress, false,
            {{0, QIecResetProcessCommand{qualifier}, {}}}};
}

QIecAsdu delayAcquisition(quint16 commonAddress, quint16 milliseconds, quint8 originatorAddress)
{
    return {QIecTypeId::C_CD_NA_1, {QIecCause::Activation, originatorAddress}, commonAddress, false,
            {{0, QIecDelayAcquisitionCommand{milliseconds}, {}}}};
}

QIecAsdu timedTest(quint16 commonAddress, quint16 counter, QIecCP56Time2a time,
                   quint8 originatorAddress)
{
    return {QIecTypeId::C_TS_TA_1, {QIecCause::Activation, originatorAddress}, commonAddress, false,
            {{0, QIecTimedTestCommand{counter}, time}}};
}

QIecAsdu endOfInitialization(quint16 commonAddress, QIecEndOfInitialization info,
                             quint8 originatorAddress)
{
    return {QIecTypeId::M_EI_NA_1, {QIecCause::Initialized, originatorAddress}, commonAddress, false,
            {{0, info, {}}}};
}

static QIecAsdu withCause(QIecAsdu asdu, QIecCause cause, bool negative,
                          std::optional<quint16> station = {})
{
    asdu.cause.code = cause;
    asdu.cause.negative = negative;
    if (station)
        asdu.commonAddress = *station;
    return asdu;
}

QIecAsdu activationConfirmation(const QIecAsdu &request, bool negative, std::optional<quint16> station)
{
    return withCause(request, QIecCause::ActivationConfirmation, negative, station);
}

QIecAsdu deactivation(const QIecAsdu &request)
{
    return withCause(request, QIecCause::Deactivation, false);
}

QIecAsdu deactivationConfirmation(const QIecAsdu &request, bool negative, std::optional<quint16> station)
{
    return withCause(request, QIecCause::DeactivationConfirmation, negative, station);
}

QIecAsdu activationTermination(const QIecAsdu &request, std::optional<quint16> station)
{
    return withCause(request, QIecCause::ActivationTermination, false, station);
}

QIecAsdu unknownTypeId(const QIecAsdu &request)
{
    return withCause(request, QIecCause::UnknownTypeId, true);
}

QIecAsdu unknownCause(const QIecAsdu &request)
{
    return withCause(request, QIecCause::UnknownCause, true);
}

QIecAsdu unknownCommonAddress(const QIecAsdu &request)
{
    return withCause(request, QIecCause::UnknownCommonAddress, true);
}

QIecAsdu unknownInformationObjectAddress(const QIecAsdu &request)
{
    return withCause(request, QIecCause::UnknownInformationObjectAddress, true);
}

std::optional<QByteArray> errorResponse(QByteArrayView request, QIecCause cause,
                                        const QIecApplicationParameters &p)
{
    if (!p.isValid() || request.size() < 2 + p.causeOfTransmissionSize + p.commonAddressSize
        || request.size() > p.maxAsduSize || cause < QIecCause::UnknownTypeId
        || cause > QIecCause::UnknownInformationObjectAddress)
        return std::nullopt;
    QByteArray response(request.data(), request.size());
    response[2] = char((quint8(request[2]) & 0x80) | 0x40 | cause);
    return response;
}
} // namespace QIecServices
