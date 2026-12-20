// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecmasterapplication.h>
#include <QtIec60870Core/qiecslaveapplication.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QDebug>

namespace {
#define CHECK(expr) do { if (!(expr)) qFatal("Line %d: %s", __LINE__, #expr); } while (false)
using State = QIecTransaction::State;
using Mode = QIecCommandHandler::Mode;
using C = QIecCause;
using T = QIecTypeId;
using Manager = QIecTransactionManager;
using Slave = QIecSlaveApplication;
using Master = QIecMasterApplication;

struct Wire : QIecEndpoint
{
    Wire *peer = nullptr;
    QIecApplicationParameters params;
    QList<QIecAsdu> sent;

    void sendAsdu(const QIecAsdu &a) override
    {
        const QIecAsduCodec codec;
        const auto bytes = codec.encode(a, params);
        CHECK(bytes);
        const auto frame = codec.decode(*bytes, params);
        CHECK(frame);
        sent.append(*frame);
        if (peer)
            emit peer->asduReceived(*frame);
    }
    void close() override { emit closed(); }
};

struct Pair
{
    Wire client, server;
    Master master;
    Slave slave;
    explicit Pair(QIecAsduValidator v = {})
        : master(client, v), slave(server, 42, v)
    {
        client.params = server.params = v.parameters;
        client.peer = &server;
        server.peer = &client;
    }
};

void tick()
{
    QEventLoop loop;
    QTimer::singleShot(40, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace
