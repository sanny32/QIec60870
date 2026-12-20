// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecfiletransfer.h>
#include <QtCore/QDebug>

namespace {
#define CHECK(expr) do { if (!(expr)) qFatal("Line %d: %s", __LINE__, #expr); } while (false)

using Transfer = QIecFileTransfer;
using State = Transfer::State;
constexpr Transfer::Address address{1, 2, 0x1234};
constexpr QIecApplicationParameters small{1, 1, 1, 12};
const QIecAsduCodec codec;

void testWire()
{
    Transfer client(address, small), server(address, small);
    CHECK(client.request() && server.serve(QByteArray::fromHex("ff010203"), 4));
    const auto exchange = [](Transfer &from, Transfer &to, const char *hex) {
        const auto message = from.takeOutgoing();
        CHECK(message);
        const auto expected = QByteArray::fromHex(hex);
        CHECK(codec.encode(*message, small) == expected);
        const auto decoded = codec.decode(expected, small);
        CHECK(decoded && to.receive(*decoded));
    };
    exchange(client, server, "7a 01 0d 01 02 3412 00 01");
    exchange(server, client, "78 01 0d 01 02 3412 040000 00");
    exchange(client, server, "7a 01 0d 01 02 3412 00 02");
    exchange(server, client, "79 01 0d 01 02 3412 01 040000 00");
    exchange(client, server, "7a 01 0d 01 02 3412 01 06");
    exchange(server, client, "7d 01 0d 01 02 3412 01 03 ff0102");
    exchange(server, client, "7d 01 0d 01 02 3412 01 01 03");
    exchange(server, client, "7b 01 0d 01 02 3412 01 03 05");
    CHECK(!client.receivedFile());
    exchange(client, server, "7c 01 0d 01 02 3412 01 03");
    exchange(server, client, "7b 01 0d 01 02 3412 01 01 05");
    exchange(client, server, "7c 01 0d 01 02 3412 01 01");
    CHECK(client.receivedFile() == QByteArray::fromHex("ff010203"));
    CHECK(server.state() == State::Completed && !server.receivedFile());
    CHECK(!client.takeOutgoing() && !server.takeOutgoing());
}

enum class Fault { None, CorruptOnce, CorruptAlways, FileSum, DropSegment };

void testExchange(QIecApplicationParameters p, int length, int sectionSize, Fault fault = Fault::None)
{
    const Transfer::Address target{1, 2, 7, quint8(p.causeOfTransmissionSize == 2 ? 9 : 0)};
    Transfer client(target, p), server(target, p);
    QByteArray data(length, 0);
    for (int i = 0; i < length; ++i)
        data[i] = char(i * 31);
    CHECK(client.request() && server.serve(data, sectionSize));
    int errors = 0;
    for (int i = 0; i < 5000; ++i) {
        auto message = client.takeOutgoing();
        const bool toServer = message.has_value();
        if (!message)
            message = server.takeOutgoing();
        if (!message)
            break;
        auto bytes = codec.encode(*message, p);
        CHECK(bytes && bytes->size() <= p.maxAsduSize);
        if (message->typeId == 125 && std::get<QIecFileSegment>(message->objects[0].payload).section == 2) {
            if (fault == Fault::DropSegment && !errors) {
                ++errors;
                continue;
            }
            if (fault == Fault::CorruptAlways || (fault == Fault::CorruptOnce && !errors)) {
                bytes->back() ^= 1;
                ++errors;
            }
        }
        if (message->typeId == 123 && fault == Fault::FileSum
            && std::get<QIecLastSection>(message->objects[0].payload).qualifier == 1) {
            bytes->back() ^= 1;
            ++errors;
        }
        const auto decoded = codec.decode(*bytes, p);
        CHECK(decoded && (toServer ? server : client).receive(*decoded));
    }
    if (fault != Fault::None)
        CHECK(errors > 0);
    if (fault == Fault::FileSum || fault == Fault::CorruptAlways) {
        CHECK(client.state() == State::Failed && !client.errorString().isEmpty());
        CHECK(server.state() == (fault == Fault::FileSum ? State::Failed : State::Cancelled));
        CHECK(!client.receivedFile());
    } else {
        CHECK(client.state() == State::Completed && server.state() == State::Completed);
        CHECK(client.receivedFile() == data);
    }
}

void testIncompleteFile()
{
    Transfer client(address);
    CHECK(client.request() && client.takeOutgoing());
    const auto deliver = [&](const char *hex) {
        const auto message = codec.decode(QByteArray::fromHex(hex), small);
        CHECK(message && client.receive(*message));
    };
    deliver("78 01 0d 01 02 3412 040000 00");
    CHECK(client.takeOutgoing());
    deliver("79 01 0d 01 02 3412 01 040000 00");
    CHECK(client.takeOutgoing());
    deliver("7d 01 0d 01 02 3412 01 02 0102");
    deliver("7b 01 0d 01 02 3412 01 01 03");
    CHECK(client.state() == State::Failed && !client.receivedFile());
    const auto rejection = client.takeOutgoing();
    CHECK(rejection && codec.encode(*rejection, small) == QByteArray::fromHex("7c 01 0d 01 02 3412 01 02"));
}

void testRejection()
{
    Transfer client(address), server(address);
    CHECK(client.request(2) && server.serve("abc"));
    auto select = client.takeOutgoing();
    CHECK(select);
    auto wrong = *select;
    wrong.commonAddress++;
    CHECK(!server.receive(wrong));
    wrong = *select;
    wrong.objects[0].address++;
    CHECK(!server.receive(wrong));
    wrong = *select;
    std::get<QIecFileCall>(wrong.objects[0].payload).file++;
    CHECK(!server.receive(wrong));
    wrong = *select;
    wrong.typeId = 125;
    CHECK(!server.receive(wrong));
    wrong = *select;
    wrong.cause.test = true;
    CHECK(!server.receive(wrong));
    CHECK(server.receive(*select));
    CHECK(!server.receive(*select));
    const auto ready = server.takeOutgoing();
    CHECK(ready && client.receive(*ready));
    CHECK(client.state() == State::Failed && !client.receivedFile());
    const auto cancel = client.takeOutgoing();
    CHECK(cancel && server.receive(*cancel) && server.state() == State::Cancelled);

    Transfer tooSmall(address, {1, 1, 1, 11});
    CHECK(!tooSmall.request() && !tooSmall.errorString().isEmpty());
    Transfer tooMany(address), zeroSize(address);
    CHECK(!tooMany.serve(QByteArray(256, 'x'), 1));
    CHECK(!zeroSize.serve("abc", 0));
    Transfer sender(address), receiver(address);
    CHECK(sender.serve("abc") && receiver.request());
    CHECK(!receiver.request());
    const auto request = receiver.takeOutgoing();
    CHECK(request && sender.receive(*request));
    sender.cancel();
    const auto aborted = sender.takeOutgoing();
    CHECK(aborted && receiver.receive(*aborted) && receiver.state() == State::Cancelled);
    CHECK(!receiver.receivedFile());
}
} // namespace

int main()
{
    testWire();
    testExchange({}, 0, 1);
    testExchange({}, 132000, 65536);
    testExchange(small, 255, 1);
    testExchange({1, 2, 2, 30}, 512, 64);
    for (auto fault : {Fault::CorruptOnce, Fault::DropSegment, Fault::CorruptAlways, Fault::FileSum})
        testExchange({}, 500, 200, fault);
    testIncompleteFile();
    testRejection();
}
