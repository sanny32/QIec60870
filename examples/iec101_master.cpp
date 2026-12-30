// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "station.h"
#include <QtIec101/qiec101master.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 2) {
        qWarning() << "Usage: iec101_master PORT";
        return 1;
    }
    QIec101Parameters parameters;
    parameters.portName = app.arguments().at(1);
    QIec101Master port;
    QObject::connect(&port, &QIecEndpoint::errorOccurred, Example::reportError);
    QObject::connect(&port, &QIec101Port::linkError, [](quint16 address, const QString &error) {
        qWarning() << "Link" << address << error;
    });
    QObject::connect(&port, &QIecEndpoint::opened, [&] {
        Example::interrogate(port, port.validator());
    });
    QTimer::singleShot(20000, [] { QCoreApplication::exit(1); });
    port.open(parameters);
    if (!port.isOpen())
        return 1;
    return app.exec();
}
