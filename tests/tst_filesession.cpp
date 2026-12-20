// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "proceduretest_p.h"
#include <QtIec60870Core/qiecfilesession.h>
#include <QtCore/QBuffer>
#include <QtCore/QElapsedTimer>
#include <cstring>

namespace {
using Session = QIecFileSession;
using Transfer = QIecFileTransfer;
constexpr Session::Address address{42, 4, 7};
const QIecCP56Time2a first = *QIecCP56Time2a::fromDateTime(
    QDateTime(QDate(2025, 1, 1), QTime(0, 0), QTimeZone::utc()));
const QIecCP56Time2a last = *QIecCP56Time2a::fromDateTime(
    QDateTime(QDate(2026, 1, 1), QTime(0, 0), QTimeZone::utc()));

struct Link
{
    Wire left, right;
    Session client, server;
    explicit Link(QIecApplicationParameters params = {})
        : client(left, 42, params), server(right, 42, params)
    {
        left.params = right.params = params;
        left.peer = &right;
        right.peer = &left;
    }
    void drain()
    {
        QElapsedTimer timer;
        timer.start();
        while (client.isBusy() || server.isBusy()) {
            CHECK(timer.elapsed() < 3000);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
    }
};

void testDirectory()
{
    Link link({1, 1, 2, 32});
    const Session::Address root{42, 0, 0};
    QList<QIecInformationObject> entries;
    for (quint32 i : {10, 11, 12, 17, 18})
        entries.append({i, QIecDirectoryEntry{1, i * 100, 0x60}, first});
    int requests = 0;
    QObject::connect(&link.server, &Session::incomingRequest, [&](quint64 id, const QIecAsdu &a) {
        ++requests;
        CHECK(a.typeId == T::F_SC_NA_1 && a.cause.code == C::Request);
        CHECK(!link.server.confirmDelete(id, true) && !link.server.provideFile(id, "data"));
        if (requests == 3) {
            CHECK(link.server.reject(id));
            return;
        }
        CHECK(!link.server.provideDirectory(id, {}));
        CHECK(link.server.provideDirectory(id, entries));
    });
    CHECK(link.client.requestDirectory(root));
    CHECK(!link.client.requestDelete(address));
    link.drain();
    CHECK(link.client.errorString().isEmpty() && link.right.sent.size() == 3);
    const auto list = link.client.directory();
    CHECK(list.size() == entries.size());
    for (qsizetype i = 0; i < list.size(); ++i) {
        const auto &entry = std::get<QIecDirectoryEntry>(list.at(i).payload);
        CHECK(list.at(i).address == entries.at(i).address && entry.length == list.at(i).address * 100);
        CHECK(entry.status == (i == list.size() - 1 ? 0x60 : 0x40));
        CHECK(std::get<QIecCP56Time2a>(list.at(i).timestamp).bytes == first.bytes);
    }
    CHECK(link.client.requestDirectory(root, 2));
    link.drain();
    CHECK(!link.client.errorString().isEmpty() && link.client.directory().isEmpty());
    CHECK(link.client.requestDirectory(root));
    link.drain();
    CHECK(requests == 3 && !link.client.errorString().isEmpty());
}

void testDelete()
{
    Link link;
    quint64 pending = 0;
    QObject::connect(&link.server, &Session::incomingRequest, [&](quint64 id, const QIecAsdu &a) {
        CHECK(std::get<QIecFileCall>(a.objects.first().payload).qualifier == QIecFileQualifier::DeleteStoredFile);
        pending = id;
    });
    CHECK(link.client.requestDelete(address));
    CHECK(pending && link.client.isBusy() && link.server.isBusy());
    CHECK(!link.server.confirmDelete(pending + 1, true));
    CHECK(link.server.confirmDelete(pending, false));
    CHECK(!link.client.errorString().isEmpty() && !link.server.confirmDelete(pending, true));
    const auto previous = pending;
    CHECK(link.client.requestDelete(address));
    CHECK(!link.server.confirmDelete(previous, true));
    CHECK(link.server.confirmDelete(pending, true));
    CHECK(!link.client.isBusy() && link.client.errorString().isEmpty());
    auto test = link.left.sent.first();
    test.cause.test = true;
    emit link.right.asduReceived(test);
    CHECK(!link.server.isBusy());
}

void testArchiveAndPush()
{
    Link link;
    const QByteArray content(1400, char(0xde));
    QBuffer source;
    source.setData(content);
    CHECK(source.open(QIODevice::ReadOnly));
    QBuffer sink;
    CHECK(sink.open(QIODevice::WriteOnly));
    int calls = 0;
    QObject::connect(&link.server, &Session::incomingRequest, [&](quint64 id, const QIecAsdu &a) {
        ++calls;
        CHECK(a.typeId == T::F_SC_NB_1);
        const auto &query = std::get<QIecQueryLog>(a.objects.first().payload);
        CHECK(query.start.bytes == first.bytes && query.end.bytes == last.bytes && query.file == 7);
        CHECK(link.server.provideFile(id, source, content.size(), 500));
    });
    quint32 done = 0;
    int updates = 0;
    QObject::connect(&link.client, &Session::progress, [&](quint32 bytes, quint32 total) {
        CHECK(total == content.size() && bytes >= done && bytes <= total);
        done = bytes;
        ++updates;
    });
    CHECK(!link.client.requestArchive(address, last, first));
    CHECK(!link.client.requestArchive(address, first, last, &source));
    CHECK(link.client.requestArchive(address, first, last, &sink));
    link.drain();
    CHECK(calls == 1 && sink.data() == content && !link.client.receivedFile());
    CHECK(link.client.errorString().isEmpty() && link.server.errorString().isEmpty());
    CHECK(done == content.size() && updates >= 6);
    CHECK(source.isOpen() && sink.isOpen());
    done = 0;
    QObject::connect(&link.client, &Session::incomingRequest, [&](quint64 id, const QIecAsdu &a) {
        CHECK(a.typeId == T::F_FR_NA_1);
        CHECK(link.client.acceptOffer(id));
    });
    CHECK(link.server.offer(address, content, 512));
    link.drain();
    CHECK(link.client.receivedFile() == content && done == content.size());
    CHECK(link.server.errorString().isEmpty());
    CHECK(link.right.sent.last().typeId == T::F_LS_NA_1);
}

void testRequestsAndFailure()
{
    Link link;
    int requests = 0;
    QObject::connect(&link.server, &Session::incomingRequest, [&](quint64 id, const QIecAsdu &) {
        ++requests;
        if (requests == 1)
            CHECK(link.server.reject(id));
        else
            CHECK(link.server.provideFile(id, "contents"));
    });
    CHECK(link.client.request(address));
    link.drain();
    CHECK(!link.client.errorString().isEmpty());
    CHECK(link.client.request(address, nullptr, 3));
    link.drain();
    CHECK(!link.client.receivedFile() && !link.server.errorString().isEmpty());
    CHECK(link.client.request(address));
    link.drain();
    CHECK(link.client.receivedFile() == QByteArray("contents"));
    CHECK(!link.client.request({41, 4, 7}));
    CHECK(!link.client.setTimeout(0));
    CHECK(link.client.setTimeout(10));
    link.left.peer = nullptr;
    CHECK(link.client.request(address));
    link.drain();
    CHECK(link.client.errorString().contains("timed out") && !link.client.receivedFile());
    CHECK(link.client.request(address));
    link.client.cancel();
    CHECK(!link.client.isBusy() && !link.client.errorString().isEmpty());
    CHECK(link.client.request(address));
    link.left.close();
    CHECK(!link.client.isBusy() && !link.client.request(address));
}


void testPendingOffer()
{
    Link link;
    quint64 pending = 0;
    QObject::connect(&link.server, &Session::incomingRequest, [&](quint64 id, const QIecAsdu &) {
        pending = id;
    });
    CHECK(link.client.offer(address, "data"));
    tick();
    CHECK(pending && link.server.isBusy());
    link.client.cancel();
    CHECK(!link.server.isBusy() && !link.server.acceptOffer(pending));
    CHECK(link.server.setTimeout(10));
    CHECK(link.client.offer(address, "data"));
    link.drain();
    CHECK(link.server.errorString().contains("timed out") && !link.server.acceptOffer(pending));
    CHECK(!link.client.errorString().isEmpty());
}

// Short reads and no seeking, including when a section is retransmitted.
class Sequential : public QIODevice
{
public:
    QByteArray bytes;
    bool isSequential() const override { return true; }
    qint64 readData(char *data, qint64 size) override
    {
        const auto count = qMin<qint64>(3, qMin<qint64>(size, bytes.size()));
        std::memcpy(data, bytes.constData(), count);
        bytes.remove(0, count);
        return count;
    }
    qint64 writeData(const char *, qint64) override { return -1; }
};

class ShortSink : public QBuffer
{
    qint64 writeData(const char *data, qint64 size) override
    {
        return QBuffer::writeData(data, qMin<qint64>(3, size));
    }
};

void testStreamingRetry()
{
    Sequential source;
    ShortSink sink;
    const QByteArray content = QByteArray("abc01234567").repeated(100);
    source.bytes = content;
    CHECK(source.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
    CHECK(sink.open(QIODevice::WriteOnly));
    Transfer sender(address), receiver(address);
    CHECK(receiver.setDestination(sink) && receiver.accept());
    CHECK(sender.offer(source, content.size(), 400));
    bool corrupted = false;
    for (int i = 0; i < 100; ++i) {
        auto frame = sender.takeOutgoing();
        const bool sending = frame.has_value();
        if (!sending)
            frame = receiver.takeOutgoing();
        if (!frame)
            break;
        if (!corrupted && frame->typeId == T::F_SG_NA_1) {
            std::get<QIecFileSegment>(frame->objects[0].payload).data[0] ^= 1;
            corrupted = true;
        }
        CHECK((sending ? receiver : sender).receive(*frame));
    }
    CHECK(corrupted && sink.data() == content && source.bytes.isEmpty());
    CHECK(receiver.state() == Transfer::State::Completed && !receiver.receivedFile());
    CHECK(sender.state() == Transfer::State::Completed);
}

void testDeviceErrors()
{
    Link link;
    Sequential broken;
    CHECK(broken.open(QIODevice::WriteOnly));
    QBuffer source;
    source.setData("abc");
    CHECK(source.open(QIODevice::ReadOnly));
    int calls = 0;
    QObject::connect(&link.server, &Session::incomingRequest, [&](quint64 id, const QIecAsdu &) {
        CHECK(link.server.acceptOffer(id, ++calls == 1 ? nullptr : &broken));
    });
    CHECK(link.client.offer(address, source, 6));
    link.drain();
    CHECK(!link.client.errorString().isEmpty() && !link.server.errorString().isEmpty());
    CHECK(link.client.offer(address, "data"));
    link.drain();
    CHECK(calls == 2 && !link.client.errorString().isEmpty() && !link.server.errorString().isEmpty());
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testDirectory();
    testDelete();
    testArchiveAndPush();
    testRequestsAndFailure();
    testPendingOffer();
    testStreamingRetry();
    testDeviceErrors();
}
