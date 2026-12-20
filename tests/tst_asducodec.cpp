// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QDebug>

namespace {
const QIecAsduCodec codec;

// Keep checks active in Release builds too.
#define CHECK(expr) do { if (!(expr)) qFatal("Line %d: %s", __LINE__, #expr); } while (false)

void checkWire(const QIecAsdu &asdu, const QByteArray &bytes, QIecApplicationParameters p = {})
{
    QString error = QStringLiteral("stale");
    const auto encoded = codec.encode(asdu, p, &error);
    if (!encoded || *encoded != bytes)
        qFatal("Type %d: expected %s, got %s (%s)", asdu.typeId, bytes.toHex().constData(),
               encoded ? encoded->toHex().constData() : "-", qPrintable(error));
    CHECK(error.isEmpty());
    for (qsizetype n = 0; n < bytes.size(); ++n) {
        CHECK(!codec.decode(QByteArrayView(bytes).first(n), p, &error));
        CHECK(!error.isEmpty());
    }
    CHECK(!codec.decode(bytes + 'x', p, &error));
    const auto decoded = codec.decode(bytes, p, &error);
    CHECK(decoded && error.isEmpty());
    CHECK(decoded->typeId == asdu.typeId);
    CHECK(decoded->commonAddress == asdu.commonAddress);
    CHECK(decoded->cause.code == asdu.cause.code);
    CHECK(decoded->cause.originatorAddress == asdu.cause.originatorAddress);
    CHECK(decoded->cause.test == asdu.cause.test);
    CHECK(decoded->cause.negative == asdu.cause.negative);
    CHECK(decoded->sequence == asdu.sequence);
    CHECK(decoded->objects.size() == asdu.objects.size());
    for (qsizetype i = 0; i < asdu.objects.size(); ++i) {
        const auto &actual = decoded->objects.at(i);
        const auto &expected = asdu.objects.at(i);
        CHECK(actual.address == expected.address);
        CHECK(actual.payload.index() == expected.payload.index());
        CHECK(actual.timestamp.index() == expected.timestamp.index());
        if (const auto *t = std::get_if<QIecCP24Time2a>(&actual.timestamp))
            CHECK(t->bytes == std::get<QIecCP24Time2a>(expected.timestamp).bytes);
        if (const auto *t = std::get_if<QIecCP56Time2a>(&actual.timestamp))
            CHECK(t->bytes == std::get<QIecCP56Time2a>(expected.timestamp).bytes);
    }
    CHECK(codec.encode(*decoded, p) == encoded);
}

void testTypes()
{
    const QIecCP24Time2a shortTime{{0x34, 0x12, 0x85}};
    const QIecCP56Time2a longTime{{0x34, 0x12, 5, 0x86, 7, 8, 0x19}};
    const QIecSinglePoint single{true, {false, true, false, true, false}};
    const QIecDoublePoint dual{QIecDoubleState::On, {false, false, true, false, true}};
    const QIecNormalizedValue normalized{-32768, {true}};
    const QIecScaledValue scaled{-2, {true, true, true, true, true}};
    const QIecFloatValue floating{-1.5f, {false, false, false, false, true}};
    const QIecSingleCommand sco{true, true, 3};
    const QIecDoubleCommand dco{QIecDoubleCommandState::Off, false, 2};

    struct Vector {
        quint8 type;
        QIecInformationObject::Payload payload;
        QIecInformationObject::Timestamp time;
        const char *hex;
    };
    const Vector vectors[] = {
        {1, single, {}, "51"}, {2, single, shortTime, "51 341285"},
        {3, dual, {}, "a2"}, {4, dual, shortTime, "a2 341285"},
        {9, normalized, {}, "0080 01"}, {10, normalized, shortTime, "0080 01 341285"},
        {11, scaled, {}, "feff f1"}, {12, scaled, shortTime, "feff f1 341285"},
        {13, floating, {}, "0000c0bf 80"}, {14, floating, shortTime, "0000c0bf 80 341285"},
        {21, QIecNormalizedValue{32767, {}}, {}, "ff7f"},
        {30, single, longTime, "51 34120586070819"},
        {31, dual, longTime, "a2 34120586070819"},
        {34, normalized, longTime, "0080 01 34120586070819"},
        {35, scaled, longTime, "feff f1 34120586070819"},
        {36, floating, longTime, "0000c0bf 80 34120586070819"},
        {45, sco, {}, "8d"}, {46, dco, {}, "09"},
        {58, sco, longTime, "8d 34120586070819"},
        {59, dco, longTime, "09 34120586070819"}
    };
    for (const auto &v : vectors) {
        const bool command = v.type >= 45;
        QIecAsdu a{v.type, {quint8(command ? 6 : 3), 0xab, command, true}, 0x1234,
                   false, {{0x56789a, v.payload, v.time}}};
        const auto header = command ? "01 c6 ab 3412 9a7856" : "01 83 ab 3412 9a7856";
        checkWire(a, QByteArray(1, char(v.type)) + QByteArray::fromHex(header)
                     + QByteArray::fromHex(v.hex));
    }
    checkWire(QIecServices::generalInterrogation(42, 3),
              QByteArray::fromHex("64 01 06 03 2a00 000000 14"));
    checkWire(QIecServices::generalInterrogation(42),
              QByteArray::fromHex("64 01 06 2a 00 14"), {1, 1, 1});
}

void testSystemServices()
{
    using Freeze = QIecCounterInterrogationCommand::Freeze;
    const QIecCP56Time2a time{{0x34, 0x12, 5, 0x86, 7, 8, 0x19}};
    checkWire(QIecServices::endOfInitialization(42, {2, true}),
              QByteArray::fromHex("46 01 04 00 2a00 000000 82"));
    checkWire(QIecServices::counterInterrogation(42),
              QByteArray::fromHex("65 01 06 00 2a00 000000 05"));
    checkWire(QIecServices::counterInterrogation(42, {3, Freeze::FreezeWithReset}, 7),
              QByteArray::fromHex("65 01 06 07 2a00 000000 83"));
    checkWire(QIecServices::read(42, 0x123456, 7),
              QByteArray::fromHex("66 01 05 07 2a00 563412"));
    checkWire(QIecServices::read(42, 0xff), QByteArray::fromHex("66 01 05 2a ff"), {1, 1, 1});
    checkWire(QIecServices::synchronizeClock(42, time),
              QByteArray::fromHex("67 01 06 00 2a00 000000 34120586070819"));
    checkWire(QIecServices::test(42), QByteArray::fromHex("68 01 06 2a 00 aa55"), {1, 1, 1});
    checkWire(QIecServices::resetProcess(42, 2),
              QByteArray::fromHex("69 01 06 00 2a00 000000 02"));
    checkWire(QIecServices::delayAcquisition(42, 59999),
              QByteArray::fromHex("6a 01 06 2a 00 5fea"), {1, 1, 1});
    checkWire(QIecServices::timedTest(42, 0xabcd, time),
              QByteArray::fromHex("6b 01 06 00 2a00 000000 cdab 34120586070819"));

    CHECK(!codec.encode(QIecServices::counterInterrogation(42, {64, Freeze::Read}), {}));
    CHECK(!codec.encode(QIecServices::counterInterrogation(42, {5, Freeze(4)}), {}));
    CHECK(!codec.encode(QIecServices::endOfInitialization(42, {128, false}), {}));
    CHECK(!codec.encode(QIecServices::delayAcquisition(42, 60000), {}));
    auto clock = QIecServices::synchronizeClock(42, time);
    clock.objects[0].timestamp = {};
    CHECK(!codec.encode(clock, {}));
    auto command = QIecServices::read(42, 1);
    command.objects.append({2, QIecReadCommand{}, {}});
    CHECK(!codec.encode(command, {}));
    for (const auto hex : {"6801062a0055aa", "6a01062a0060ea", "6681052a01",
                           "6602052a0102", "6901062a0101", "4601042a0100"})
        CHECK(!codec.decode(QByteArray::fromHex(hex), {1, 1, 1}));
}

void testIntegratedTotals()
{
    const QIecIntegratedTotal total{-2, 31, true, false, true};
    QIecAsdu a{15, {37}, 42, true, {{1, total, {}}, {2, QIecIntegratedTotal{1, 0, false, true}, {}}}};
    checkWire(a, QByteArray::fromHex("0f 82 25 00 2a00 010000 feffffff bf 01000000 40"));
    a.sequence = false;
    a.objects.removeLast();
    a.typeId = 16;
    a.objects[0].timestamp = QIecCP24Time2a{{1, 2, 3}};
    checkWire(a, QByteArray::fromHex("10 01 25 00 2a00 010000 feffffff bf 010203"));
    a.typeId = 37;
    a.objects[0].timestamp = QIecCP56Time2a{{1, 2, 3, 4, 5, 6, 7}};
    checkWire(a, QByteArray::fromHex("25 01 25 00 2a00 010000 feffffff bf 01020304050607"));
    a.sequence = true;
    CHECK(!codec.encode(a, {}));
    a.sequence = false;
    a.objects[0].payload = QIecIntegratedTotal{0, 32};
    CHECK(!codec.encode(a, {}));
}

void testAddresses()
{
    QIecAsdu a{1, {3}, 0xfe, false, {{0xff, QIecSinglePoint{true, {}}, {}},
                                      {0x100, QIecSinglePoint{}, {}}}};
    checkWire(a, QByteArray::fromHex("01 02 03 fe ff00 01 0001 00"), {1, 1, 2});
    a.sequence = true;
    checkWire(a, QByteArray::fromHex("01 82 03 fe ff00 01 00"), {1, 1, 2});
    for (quint8 cot : {1, 2}) {
        for (quint8 ca : {1, 2}) {
            for (quint8 ioa : {1, 2, 3}) {
                const QIecApplicationParameters p{cot, ca, ioa};
                a.objects[0].address = (1u << (ioa * 8)) - 2;
                a.objects[1].address = a.objects[0].address + 1;
                const auto bytes = codec.encode(a, p);
                CHECK(bytes && bytes->size() == 2 + cot + ca + ioa + 2);
                checkWire(a, *bytes, p);
                ++a.objects[1].address;
                CHECK(!codec.encode(a, p));
            }
        }
    }

    a.objects.clear();
    for (quint32 i = 0; i < 127; ++i)
        a.objects.append({i, QIecSinglePoint{}, {}});
    checkWire(a, QByteArray::fromHex("01 ff 03 00 fe00 000000") + QByteArray(127, 0));
    a.objects.append({127, QIecSinglePoint{}, {}});
    CHECK(!codec.encode(a, {}));

    a.objects.resize(80);
    a.typeId = 11;
    for (auto &o : a.objects)
        o.payload = QIecScaledValue{};
    const auto bytes = QByteArray::fromHex("0b d0 03 00 fe00 000000") + QByteArray(240, 0);
    checkWire(a, bytes);
    CHECK(!codec.encode(a, {2, 2, 3, 248}));
    CHECK(!codec.decode(bytes, {2, 2, 3, 248}));
    a.objects.append({80, QIecScaledValue{}, {}});
    const auto larger = QByteArray::fromHex("0b d1 03 00 fe00 000000") + QByteArray(243, 0);
    CHECK(!codec.encode(a, {}));
    CHECK(!codec.decode(larger, {}));
    checkWire(a, larger, {2, 2, 3, 252});
}

void testErrors()
{
    const QIecApplicationParameters p{1, 1, 1};
    QString error;
    for (const auto hex : {"ff0103010001", "01000301", "01820301ff0001",
                           "010103010002", "030103010004", "0901030100000008",
                           "0d010301000000000004", "2d0106010002", "2e0106010000",
                           "2e0106010003", "648106010014", "640106010114",
                           "2d02060100010101", "028103010001000000"}) {
        error.clear();
        CHECK(!codec.decode(QByteArray::fromHex(hex), p, &error));
        CHECK(!error.isEmpty());
    }

    auto a = QIecServices::generalInterrogation(1);
    const auto valid = QByteArray::fromHex("640106010014");
    const QIecApplicationParameters invalid[] = {
        {0, 1, 1}, {3, 1, 1}, {1, 0, 1}, {1, 3, 1}, {1, 1, 0}, {1, 1, 4},
        {1, 1, 1, 0}, {1, 1, 1, 255}
    };
    for (const auto &params : invalid) {
        CHECK(!codec.encode(a, params));
        CHECK(!codec.decode(valid, params));
    }
    CHECK(!codec.encode(QIecServices::generalInterrogation(256), p));
    CHECK(!codec.encode(QIecServices::generalInterrogation(1, 1), p));
    a.cause.code = 64;
    CHECK(!codec.encode(a, p));
    a.cause.code = 6;
    a.sequence = true;
    CHECK(!codec.encode(a, p));
    a.sequence = false;
    a.objects[0].address = 1;
    CHECK(!codec.encode(a, p));
    a.typeId = 1;
    CHECK(!codec.encode(a, p, &error) && !error.isEmpty());
    a.objects[0].payload = QIecSinglePoint{true, {true}};
    CHECK(!codec.encode(a, p));
    a.objects[0].payload = QIecSinglePoint{};
    a.objects[0].timestamp = QIecCP24Time2a{};
    CHECK(!codec.encode(a, p));
    a.typeId = 30;
    CHECK(!codec.encode(a, p));
    a.objects[0].timestamp = {};
    CHECK(!codec.encode(a, p));
    a.typeId = 45;
    a.objects[0].payload = QIecSingleCommand{true, true, 32};
    CHECK(!codec.encode(a, p));
    a.typeId = 46;
    a.objects[0].payload = QIecDoubleCommand{QIecDoubleCommandState(3)};
    CHECK(!codec.encode(a, p));
    a.typeId = 21;
    a.objects[0].payload = QIecNormalizedValue{0, {true}};
    CHECK(!codec.encode(a, p));
    a.objects[0].payload = QIecNormalizedValue{};
    a.sequence = true;
    a.objects.append({3, QIecNormalizedValue{}, {}});
    CHECK(!codec.encode(a, p));
    a.objects.clear();
    CHECK(!codec.encode(a, p));
}
} // namespace

int main()
{
    testTypes();
    testSystemServices();
    testIntegratedTotals();
    testAddresses();
    testErrors();
}
