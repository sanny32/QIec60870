// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecservices.h>
#include "qiecprocedure_p.h"

QIecMasterApplication::QIecMasterApplication(QIecEndpoint &endpoint, QIecAsduValidator validator,
                                               QObject *parent)
    : QObject(parent), m_transactions(endpoint, validator, this)
{
    validator.direction = QIecAsduValidator::Direction::Monitor;
    connect(&m_transactions, &QIecTransactionManager::unmatchedAsdu, this,
            [this, validator](const QIecAsdu &a) {
        if (!validator.validate(a))
            return;
        if (a.typeId == QIecTypeId::M_EI_NA_1 && a.cause.code == QIecCause::Initialized)
            emit initialized(a);
        else if (a.cause.code == QIecCause::Spontaneous || a.cause.code == QIecCause::Periodic
                 || a.cause.code == QIecCause::BackgroundScan || a.cause.code == QIecCause::ReturnLocal
                 || a.cause.code == QIecCause::ReturnRemote)
            emit monitoringReceived(a);
    });
}

QIecTransaction::Handle QIecMasterApplication::interrogate(quint16 station, quint8 group,
                                                            quint8 originator, int timeoutMs)
{
    if (group > 16)
        return {};
    auto request = QIecServices::generalInterrogation(station, originator);
    request.objects.first().payload = QIecInterrogationCommand{quint8(20 + group)};
    return m_transactions.start(request, timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::execute(QIecAsdu command, int timeoutMs)
{
    if (!QIecPrivate::setSelect(command, false))
        return {};
    command.cause.code = QIecCause::Activation;
    return m_transactions.start(command, timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::select(QIecAsdu command, int timeoutMs)
{
    if (!QIecPrivate::setSelect(command, true))
        return {};
    command.cause.code = QIecCause::Activation;
    return m_transactions.start(command, timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::selectAndExecute(QIecAsdu command, int timeoutMs)
{
    if (!QIecPrivate::setSelect(command, true))
        return {};
    command.cause.code = QIecCause::Activation;
    return m_transactions.start(command, timeoutMs, true);
}

QIecTransaction::Handle QIecMasterApplication::cancelSelection(QIecAsdu command, int timeoutMs)
{
    if (!QIecPrivate::setSelect(command, true))
        return {};
    return m_transactions.start(QIecServices::deactivation(command), timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::interrogateCounters(
    quint16 station, QIecCounterInterrogationCommand command, quint8 originator, int timeoutMs)
{
    return m_transactions.start(QIecServices::counterInterrogation(station, command, originator), timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::read(quint16 station, quint32 address,
                                                    quint8 originator, int timeoutMs)
{
    return m_transactions.start(QIecServices::read(station, address, originator), timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::synchronizeClock(quint16 station, QIecCP56Time2a time,
                                                                quint8 originator, int timeoutMs)
{
    return m_transactions.start(QIecServices::synchronizeClock(station, time, originator), timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::test(quint16 station, quint8 originator, int timeoutMs)
{
    return m_transactions.start(QIecServices::test(station, originator), timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::timedTest(quint16 station, quint16 counter,
                                                         QIecCP56Time2a time, quint8 originator, int timeoutMs)
{
    return m_transactions.start(QIecServices::timedTest(station, counter, time, originator), timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::resetProcess(quint16 station, quint8 qualifier,
                                                            quint8 originator, int timeoutMs)
{
    return m_transactions.start(QIecServices::resetProcess(station, qualifier, originator), timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::measureDelay(quint16 station, quint8 originator, int timeoutMs)
{
    return m_transactions.start(QIecServices::delayAcquisition(station, 0, originator), timeoutMs);
}

bool QIecMasterApplication::loadDelay(quint16 station, quint16 milliseconds, quint8 originator)
{
    auto a = QIecServices::delayAcquisition(station, milliseconds, originator);
    a.cause.code = QIecCause::Spontaneous;
    return m_transactions.sendDelay(a);
}

QIecTransaction::Handle QIecMasterApplication::loadParameter(
    quint16 station, quint32 address, const QIecInformationObject::Payload &parameter,
    quint8 originator, int timeoutMs)
{
    QIecTypeId type;
    if (std::holds_alternative<QIecNormalizedParameter>(parameter))
        type = QIecTypeId::P_ME_NA_1;
    else if (std::holds_alternative<QIecScaledParameter>(parameter))
        type = QIecTypeId::P_ME_NB_1;
    else if (std::holds_alternative<QIecFloatParameter>(parameter))
        type = QIecTypeId::P_ME_NC_1;
    else
        return {};
    return m_transactions.start({type, {QIecCause::Activation, originator}, station, false,
                                 {{address, parameter, {}}}}, timeoutMs);
}

QIecTransaction::Handle QIecMasterApplication::activateParameter(
    quint16 station, quint32 address, quint8 qualifier, bool activate, quint8 originator, int timeoutMs)
{
    const auto cause = activate ? QIecCause::Activation : QIecCause::Deactivation;
    return m_transactions.start({QIecTypeId::P_AC_NA_1, {cause, originator}, station, false,
                                 {{address, QIecParameterActivation{qualifier}, {}}}}, timeoutMs);
}
