// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "station.h"
#include <QtIec101/qiec101slave.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 2) {
        qWarning() << "Usage: iec101_slave PORT";
        return 1;
    }
    QIec101Parameters parameters;
    parameters.portName = app.arguments().at(1);
    QIec101Slave port;
    QObject::connect(&port, &QIecEndpoint::errorOccurred, Example::reportError);
    QObject::connect(&port, &QIec101Port::linkError, [](quint16 address, const QString &error) {
        qWarning() << "Link" << address << error;
    });

    port.open(parameters);
    if (!port.isOpen())
        return 1;
    Example::serve(port, port.validator());
    return app.exec();
}
