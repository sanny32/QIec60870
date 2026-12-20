// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QDebug>
#include <bitset>

namespace {
const QIecAsduCodec codec;
std::bitset<256> checkedTypes;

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
    checkedTypes.set(asdu.typeId);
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

void testMonitoring()
{
    const QIecCP24Time2a t3{{1, 2, 3}};
    const QIecCP56Time2a t7{{1, 2, 3, 4, 5, 6, 7}};
    const QIecStepPosition step{-64, true, {true, false, false, false, true}};
    const QIecBitString bits{0x89abcdef, {false, true}};
    const QIecProtectionQuality quality{true, false, true, false, true};
    const QIecProtectionEvent event{QIecDoubleState::On, quality, 59999};
    const QIecProtectionStart start{0x31, quality, 0x1234};
    const QIecProtectionOutput output{0x0a, quality, 0x5678};
    const QIecPackedSinglePoints packed{0x8001, 0x0102, {false, false, false, true}};

    struct Vector {
        quint8 type;
        QIecInformationObject::Payload payload;
        QIecInformationObject::Timestamp time;
        const char *hex;
    };
    const Vector vectors[] = {
        {5, step, {}, "c0 81"}, {6, step, t3, "c0 81 010203"},
        {7, bits, {}, "efcdab89 10"}, {8, bits, t3, "efcdab89 10 010203"},
        {17, event, t3, "aa 5fea 010203"}, {18, start, t3, "31 a8 3412 010203"},
        {19, output, t3, "0a a8 7856 010203"}, {20, packed, {}, "0180 0201 40"},
        {32, step, t7, "c0 81 01020304050607"}, {33, bits, t7, "efcdab89 10 01020304050607"},
        {38, event, t7, "aa 5fea 01020304050607"}, {39, start, t7, "31 a8 3412 01020304050607"},
        {40, output, t7, "0a a8 7856 01020304050607"}
    };
    for (const auto &v : vectors) {
        const QIecAsdu a{v.type, {3}, 1, false, {{2, v.payload, v.time}}};
        checkWire(a, QByteArray(1, char(v.type)) + QByteArray::fromHex("01 03 01 02")
                     + QByteArray::fromHex(v.hex), {1, 1, 1});
    }
    checkWire({5, {3}, 1, true, {{2, step, {}}, {3, QIecStepPosition{63, false, {}}, {}}}},
              QByteArray::fromHex("05 82 03 01 02 c081 3f00"), {1, 1, 1});
    const auto decoded = codec.decode(QByteArray::fromHex("05 01 03 01 02 ff00"), {1, 1, 1});
    CHECK(decoded && std::get<QIecStepPosition>(decoded->objects.first().payload).value == -1);
    checkWire({17, {3}, 1, false, {{2, event, t3}, {4, event, t3}}},
              QByteArray::fromHex("11 02 03 01 02 aa5fea010203 04 aa5fea010203"), {1, 1, 1});
}

void testControlsAndParameters()
{
    const QIecCP56Time2a time{{1, 2, 3, 4, 5, 6, 7}};
    struct Command {
        quint8 type;
        QIecInformationObject::Payload payload;
        const char *hex;
    };
    const Command commands[] = {
        {47, QIecRegulatingCommand{QIecRegulatingCommand::Direction::Higher, true, 3}, "8e"},
        {48, QIecNormalizedSetpoint{-32768, true, 127}, "0080 ff"},
        {49, QIecScaledSetpoint{-2, false, 1}, "feff 01"},
        {50, QIecFloatSetpoint{-1.5f, true, 0}, "0000c0bf 80"},
        {51, QIecBitStringCommand{0x87654321}, "21436587"},
        {110, QIecNormalizedParameter{32767, 0xc1}, "ff7f c1"},
        {111, QIecScaledParameter{-1, 0x42}, "ffff 42"},
        {112, QIecFloatParameter{1.5f, 0x81}, "0000c03f 81"},
        {113, QIecParameterActivation{3}, "03"}
    };
    for (const auto &v : commands) {
        QIecAsdu a{v.type, {6, 7}, 42, false, {{0x123456, v.payload, {}}}};
        const auto body = QByteArray::fromHex("01 06 07 2a00 563412") + QByteArray::fromHex(v.hex);
        checkWire(a, QByteArray(1, char(v.type)) + body);
        if (v.type <= 51) {
            a.typeId += 13;
            a.objects[0].timestamp = time;
            checkWire(a, QByteArray(1, char(a.typeId)) + body + QByteArray::fromHex("01020304050607"));
        }
        a.sequence = true;
        CHECK(!codec.encode(a, {}));
        a.sequence = false;
        a.objects.append(a.objects.first());
        CHECK(!codec.encode(a, {}));
    }
}

void testFiles()
{
    const QIecCP56Time2a start{{1, 2, 3, 4, 5, 6, 7}};
    const QIecCP56Time2a end{{8, 9, 10, 11, 12, 1, 2}};
    const QIecApplicationParameters p{1, 1, 1};
    const auto file = [](quint8 type, const QIecInformationObject::Payload &payload) {
        return QIecAsdu{type, {13}, 1, false, {{2, payload, {}}}};
    };
    checkWire(file(120, QIecFileReady{0x1234, 0xabcdef, 0x80}),
              QByteArray::fromHex("78 01 0d 01 02 3412 efcdab 80"), p);
    checkWire(file(121, QIecSectionReady{0x1234, 3, 0xffffff, 0}),
              QByteArray::fromHex("79 01 0d 01 02 3412 03 ffffff 00"), p);
    checkWire(file(122, QIecFileCall{0x1234, 3, 5}),
              QByteArray::fromHex("7a 01 0d 01 02 3412 03 05"), p);
    checkWire(file(123, QIecLastSection{0x1234, 3, 3, 0xde}),
              QByteArray::fromHex("7b 01 0d 01 02 3412 03 03 de"), p);
    checkWire(file(124, QIecFileAck{0x1234, 3, 0x24}),
              QByteArray::fromHex("7c 01 0d 01 02 3412 03 24"), p);
    checkWire(file(125, QIecFileSegment{0x1234, 3, QByteArray::fromHex("00ff80")}),
              QByteArray::fromHex("7d 01 0d 01 02 3412 03 03 00ff80"), p);
    checkWire(file(125, QIecFileSegment{1, 1, {}}),
              QByteArray::fromHex("7d 01 0d 01 02 0100 01 00"), p);
    QIecAsdu directory{126, {13}, 1, true,
                       {{2, QIecDirectoryEntry{1, 0xabc123, 0}, start},
                        {3, QIecDirectoryEntry{2, 123, 0x20}, end}}};
    checkWire(directory, QByteArray::fromHex("7e 82 0d 01 02 0100 23c1ab 00 01020304050607"
                                             " 0200 7b0000 20 08090a0b0c0102"), p);
    directory.sequence = false;
    CHECK(!codec.encode(directory, p));
    checkWire(file(127, QIecQueryLog{0x1234, start, end}),
              QByteArray::fromHex("7f 01 0d 01 02 3412 01020304050607 08090a0b0c0102"), p);

    CHECK(!codec.encode(file(120, QIecFileReady{1, 0x1000000, 0}), p));
    CHECK(!codec.encode(file(121, QIecSectionReady{1, 1, 0x1000000, 0}), p));
    CHECK(!codec.encode(file(125, QIecFileAck{}), p));
    for (const auto params : {p, QIecApplicationParameters{}}) {
        const bool compact = params.commonAddressSize == 1;
        const auto header = QByteArray::fromHex(compact ? "7d010d0102010001" : "7d010d000100020000010001");
        const auto capacity = params.maxAsduSize - header.size() - 1;
        const QByteArray data(capacity, char(0xab));
        checkWire(file(125, QIecFileSegment{1, 1, data}), header + char(capacity) + data, params);
        CHECK(!codec.encode(file(125, QIecFileSegment{1, 1, data + 'x'}), params));
        CHECK(!codec.decode(header + char(capacity + 1) + data + 'x', params));
        CHECK(!codec.decode(header + char(capacity - 1) + data, params));
    }
}

void testInvalidElements()
{
    const QIecApplicationParameters p{1, 1, 1};
    const QIecCP24Time2a time{{1, 2, 3}};
    const auto invalid = [&](quint8 type, QIecInformationObject::Payload payload,
                             QIecInformationObject::Timestamp stamp = {}) {
        CHECK(!codec.encode({type, {3}, 1, false, {{2, payload, stamp}}}, p));
    };
    invalid(5, QIecStepPosition{-65, false, {}});
    invalid(5, QIecStepPosition{64, true, {}});
    invalid(17, QIecProtectionEvent{QIecDoubleState::Off, {}, 60000}, time);
    invalid(18, QIecProtectionStart{64, {}, 0}, time);
    invalid(19, QIecProtectionOutput{16, {}, 0}, time);
    invalid(47, QIecRegulatingCommand{QIecRegulatingCommand::Direction::Lower, false, 32});
    invalid(48, QIecNormalizedSetpoint{0, false, 128});
    invalid(49, QIecScaledSetpoint{0, false, 128});
    invalid(50, QIecFloatSetpoint{0, true, 128});
    invalid(110, QIecNormalizedSetpoint{});
    invalid(127, QIecQueryLog{}, time);
    for (const auto hex : {"05 01 03 01 02 00 04", "07 01 03 01 02 01020304 02",
                           "14 01 03 01 02 01020304 08", "11 01 03 01 02 04 0000 010203",
                           "12 01 03 01 02 40 00 0000 010203", "13 01 03 01 02 01 01 0000 010203",
                           "2f 01 06 01 02 00", "2f 01 06 01 02 03", "71 81 06 01 02 01",
                           "7d 81 0d 01 02 01000100", "7d 02 0d 01 02 01000100 03 01000100",
                           "7e 01 0d 01 02 0100 000000 00 01020304050607"}) {
        QString error;
        CHECK(!codec.decode(QByteArray::fromHex(hex), p, &error) && !error.isEmpty());
    }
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
    testMonitoring();
    testControlsAndParameters();
    testFiles();
    testInvalidElements();
    testSystemServices();
    testIntegratedTotals();
    testAddresses();
    testErrors();
    // Require a successful reference vector for every supported Type ID.
    for (int id = 0; id < 256; ++id) {
        const bool supported = (id >= 1 && id <= 21) || (id >= 30 && id <= 40)
            || (id >= 45 && id <= 51) || (id >= 58 && id <= 64) || id == 70
            || (id >= 100 && id <= 107) || (id >= 110 && id <= 113) || (id >= 120 && id <= 127);
        if (checkedTypes.test(id) != supported)
            qFatal("Unexpected ASDU test coverage for type %d", id);
    }
}
