// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"
#include <optional>

class QIecAsduBuilder
{
public:
    explicit QIecAsduBuilder(QIecApplicationParameters parameters = {}) : m_parameters(parameters) {}

    void setTypeId(QIecTypeId type) { m_header.typeId = type; }
    void setCause(QIecCause cause) { m_header.cause = {cause}; }
    void setCause(QIecCauseOfTransmission cause) { m_header.cause = cause; }
    void setCommonAddress(quint16 address) { m_header.commonAddress = address; }
    void addObject(const QIecInformationObject &object) { m_objects.append(object); }
    void addObject(quint32 address, const QIecInformationObject::Payload &payload,
                   const QIecInformationObject::Timestamp &timestamp = {})
    {
        addObject({address, payload, timestamp});
    }
    void clearObjects() { m_objects.clear(); }

    // Preserve insertion order. Structural errors fail the entire batch.
    // Use QIecAsduValidator separately for profile and direction checks.
    std::optional<QList<QIecAsdu>> build(QString *error = nullptr) const;

private:
    QIecApplicationParameters m_parameters;
    QIecAsdu m_header;
    QList<QIecInformationObject> m_objects;
};
