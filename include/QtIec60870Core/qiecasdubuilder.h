// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"
#include <optional>

class QIecAsduBuilder
{
public:
    explicit QIecAsduBuilder(QIecApplicationParameters parameters = {}) : _parameters(parameters) {}

    void setTypeId(QIecTypeId type) { _header.typeId = type; }
    void setCause(QIecCause cause) { _header.cause = {cause}; }
    void setCause(QIecCauseOfTransmission cause) { _header.cause = cause; }
    void setCommonAddress(quint16 address) { _header.commonAddress = address; }
    void addObject(const QIecInformationObject &object) { _objects.append(object); }
    void addObject(quint32 address, const QIecInformationObject::Payload &payload,
                   const QIecInformationObject::Timestamp &timestamp = {})
    {
        addObject({address, payload, timestamp});
    }
    void clearObjects() { _objects.clear(); }

    // Preserve insertion order. Structural errors fail the entire batch.
    // Use QIecAsduValidator separately for profile and direction checks.
    std::optional<QList<QIecAsdu>> build(QString *error = nullptr) const;

private:
    QIecApplicationParameters _parameters;
    QIecAsdu _header;
    QList<QIecInformationObject> _objects;
};
