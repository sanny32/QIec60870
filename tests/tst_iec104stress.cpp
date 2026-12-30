// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "tcp_test_p.h"
#include <QtIec104/qiec104client.h>
#include <QtIec104/qiec104server.h>
#include <array>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    constexpr int count = 2000;
    std::array<int, 4> received{};
    std::array<QIec104Client, 4> clients;
    QIec104Server server;
    QIec104ConnectionParameters params;
    params.maxQueuedAsdus = count;
    params.k = 16;
    params.w = 8;
    QEventLoop loop;
    int completed = 0;
    QObject::connect(&server, &QIec104Server::sessionOpened, [](QIec104ServerSession *session) {
        QObject::connect(session, &QIec104Connection::dataTransferChanged, [session](bool active) {
            if (!active)
                return;
            QIecAsdu event{QIecTypeId::M_SP_NA_1, {QIecCause::Spontaneous}, 42, false,
                           {{1, QIecSinglePoint{true, {}}, {}}}};
            for (int i = 1; i <= count; ++i) {
                event.objects.first().address = i;
                CHECK(session->trySendAsdu(event));
            }
        });
    });
    server.listen(QHostAddress::LocalHost, 0, params);
    CHECK(server.isListening());
    for (size_t i = 0; i < clients.size(); ++i) {
        auto &client = clients[i];
        QObject::connect(&client, &QIecEndpoint::asduReceived, &loop, [&, i](const QIecAsdu &a) {
            CHECK(a.objects.size() == 1 && a.objects.first().address == quint32(++received[i]));
            if (received[i] == count && ++completed == int(clients.size()))
                loop.quit();
        });
        client.connectToHost(QStringLiteral("127.0.0.1"), server.serverPort(), params);
    }
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    loop.exec();
    CHECK(completed == int(clients.size()));
    for (auto &client : clients) {
        const auto stats = client.statistics();
        CHECK(stats.framesReceived >= count + 1 && stats.bytesReceived >= count * 16);
        CHECK(stats.framesSent >= count / params.w && !stats.errors && !stats.retries);
        client.close();
    }
    server.close();
}
