// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "station.h"
#include <QtIec104/qiec104client.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QIec104Client client;
    QObject::connect(&client, &QIecEndpoint::errorOccurred, Example::reportError);
    QObject::connect(&client, &QIec104Connection::dataTransferChanged, [&](bool active) {
        if (active) {
            QIecAsduValidator validator;
            validator.profile = QIecAsduValidator::Profile::Iec104;
            Example::interrogate(client, validator);
        }
    });
    client.connectToHost(app.arguments().value(1, "127.0.0.1"), app.arguments().value(2, "2404").toUShort());
    QTimer::singleShot(45000, [] { QCoreApplication::exit(1); });
    return app.exec();
}
