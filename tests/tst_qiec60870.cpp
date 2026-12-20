// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecservices.h>

#ifdef HAVE_QtIec101
#include <QtIec101/qiec101master.h>
#include <QtIec101/qiec101slave.h>
#endif
#ifdef HAVE_QtIec104
#include <QtIec104/qiec104client.h>
#include <QtIec104/qiec104server.h>
#endif

static_assert(QIecApplicationParameters{}.isValid());
static_assert(QIecApplicationParameters{1, 1, 1}.isValid());
static_assert(!QIecApplicationParameters{2, 2, 4}.isValid());

int main()
{
    const auto request = QIecServices::generalInterrogation(42, 3);
    if (request.typeId != 100 || request.commonAddress != 42 || request.cause.code != 6
        || request.cause.originatorAddress != 3 || request.objects.size() != 1)
        return 1;

    const auto &object = request.objects.first();
    const auto *command = std::get_if<QIecInterrogationCommand>(&object.payload);
    if (object.address != 0 || !command || command->qualifier != 20)
        return 2;

#ifdef HAVE_QtIec101
    if (!QIec101Master::staticMetaObject.inherits(&QIecEndpoint::staticMetaObject)
        || !QIec101Slave::staticMetaObject.inherits(&QIecEndpoint::staticMetaObject))
        return 3;
#endif
#ifdef HAVE_QtIec104
    if (!QIec104Client::staticMetaObject.inherits(&QIecEndpoint::staticMetaObject)
        || !QIec104ServerSession::staticMetaObject.inherits(&QIecEndpoint::staticMetaObject)
        || QIec104Server::staticMetaObject.indexOfSignal("sessionOpened(QIec104ServerSession*)") < 0)
        return 4;
#endif
    return 0;
}
