// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "station.h"
#include <QtIec104/qiec104server.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QIec104Server server;
    QObject::connect(&server, &QIec104Server::errorOccurred, Example::reportError);
    QObject::connect(&server, &QIec104Server::sessionOpened, [](QIec104ServerSession *session) {
        QIecAsduValidator validator;
        validator.profile = QIecAsduValidator::Profile::Iec104;
        Example::serve(*session, validator);
    });
    server.listen(QHostAddress::LocalHost, app.arguments().value(1, "2404").toUShort());
    if (!server.isListening())
        return 1;
    qInfo() << "Listening on 127.0.0.1 port" << server.serverPort();
    return app.exec();
}
