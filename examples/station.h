// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>

namespace Example {
inline void reportError(const QString &message)
{
    qWarning().noquote() << message;
    QTimer::singleShot(0, [] { QCoreApplication::exit(1); });
}

inline void serve(QIecEndpoint &endpoint, const QIecAsduValidator &validator)
{
    auto *slave = new QIecSlaveApplication(endpoint, 42, validator, &endpoint);
    QObject::connect(slave, &QIecSlaveApplication::interrogationRequested,
                     [slave](quint64 id, quint8 group, quint8) {
        if (group) {
            slave->rejectInterrogation(id);
            return;
        }
        QIecAsdu points;
        points.typeId = QIecTypeId::M_SP_NA_1;
        points.objects.append({100, QIecSinglePoint{true, {}}, {}});
        points.objects.append({101, QIecSinglePoint{false, {}}, {}});
        if (!slave->respondToInterrogation(id, {points}))
            qWarning() << "Could not send interrogation response";
    });
}

inline void interrogate(QIecEndpoint &endpoint, const QIecAsduValidator &validator)
{
    auto *master = new QIecMasterApplication(endpoint, validator, &endpoint);
    auto *manager = master->transactions();
    QObject::connect(manager, &QIecTransactionManager::dataReceived,
                     [](QIecTransaction::Handle, const QIecAsdu &a) {
        for (const auto &object : a.objects) {
            if (const auto *point = std::get_if<QIecSinglePoint>(&object.payload))
                qInfo() << "IOA" << object.address << "state" << point->value;
        }
    });
    QObject::connect(manager, &QIecTransactionManager::finished, [](QIecTransaction::Handle tx) {
        qInfo() << "Objects received" << tx->objectCount();
        QCoreApplication::exit(tx->state() == QIecTransaction::State::Completed ? 0 : 1);
    });
    if (!master->interrogate(42))
        reportError(manager->errorString());
}
}
