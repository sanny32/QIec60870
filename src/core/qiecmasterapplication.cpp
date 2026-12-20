// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecservices.h>
#include "qiecprocedure_p.h"

QIecMasterApplication::QIecMasterApplication(QIecEndpoint &endpoint, QIecAsduValidator validator,
                                               QObject *parent)
    : QObject(parent), m_transactions(endpoint, validator, this)
{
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
