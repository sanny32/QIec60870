// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>

namespace {
#define CHECK(...) do { if (!(__VA_ARGS__)) qFatal("Line %d: %s", __LINE__, #__VA_ARGS__); } while (false)
#define WAIT(...) CHECK(waitFor([&] { return (__VA_ARGS__); }))
template<class Condition>
bool waitFor(Condition done)
{
    if (done())
        return true;
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (done())
            loop.quit();
    });
    poll.start(1);
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    return done();
}
}
