// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QDebug>

#ifdef QIEC_TEST_LIB60870
QByteArray compareLib60870(const QIecAsdu &a, QIecApplicationParameters p, const QByteArray &wire);
#endif

namespace {
#define CHECK(expr) do { if (!(expr)) qFatal("Line %d: %s", __LINE__, #expr); } while (false)

void check(const QIecAsdu &a, QIecApplicationParameters p, QByteArray body)
{
    // Fixed little-endian fields truncated to the configured IEC 101 widths.
    QByteArray expected;
    expected.append(char(a.typeId));
    expected.append(char(a.objects.size() | (a.sequence ? 0x80 : 0)));
    expected.append(char(a.cause.code | (a.cause.negative ? 0x40 : 0) | (a.cause.test ? 0x80 : 0)));
    if (p.causeOfTransmissionSize == 2)
        expected.append(char(0x35));
    expected += QByteArray::fromHex("3421").left(p.commonAddressSize);
    expected += body;

    const QIecAsduCodec codec;
    const auto encoded = codec.encode(a, p);
    if (!encoded || *encoded != expected)
        qFatal("ASDU %d: expected %s, got %s", a.typeId, expected.toHex().constData(),
               encoded ? encoded->toHex().constData() : "encoding failed");

#ifdef QIEC_TEST_LIB60870
    expected = compareLib60870(a, p, *encoded);
#endif
    const auto decoded = codec.decode(expected, p);
    CHECK(decoded && decoded->typeId == a.typeId && decoded->commonAddress == a.commonAddress);
    CHECK(decoded->cause.code == a.cause.code && decoded->cause.originatorAddress == a.cause.originatorAddress);
    CHECK(decoded->cause.negative == a.cause.negative && decoded->cause.test == a.cause.test);
    CHECK(decoded->sequence == a.sequence && decoded->objects.size() == a.objects.size());
    for (qsizetype i = 0; i < a.objects.size(); ++i) {
        CHECK(decoded->objects.at(i).address == a.objects.at(i).address);
        CHECK(decoded->objects.at(i).payload.index() == a.objects.at(i).payload.index());
    }
    CHECK(codec.encode(*decoded, p) == encoded);
}

void profile(QIecApplicationParameters p)
{
    const quint8 oa = p.causeOfTransmissionSize == 2 ? 0x35 : 0;
    const quint16 ca = p.commonAddressSize == 2 ? 0x2134 : 0x34;
    const int width = p.informationObjectAddressSize;
    const quint32 ioa = width == 3 ? 0x345612 : width == 2 ? 0x5612 : 0x12;
    const auto addr = QByteArray::fromHex("125634").left(width);
    const auto zero = QByteArray(width, 0);

    check({1, {3, oa}, ca, true, {{ioa, QIecSinglePoint{true, {false, true}}, {}},
                                  {ioa + 1, QIecSinglePoint{false, {}}, {}}}},
          p, addr + QByteArray::fromHex("1100"));
    check({11, {3, oa}, ca, false, {{ioa, QIecScaledValue{-1234, {true}}, {}},
                                    {ioa + 3, QIecScaledValue{1234, {}}, {}}}},
          p, addr + QByteArray::fromHex("2efb01") + QByteArray::fromHex("155634").left(width)
              + QByteArray::fromHex("d20400"));
    check({13, {3, oa}, ca, false, {{ioa, QIecFloatValue{-1.5f, {}}, {}}}},
          p, addr + QByteArray::fromHex("0000c0bf00"));
    check({45, {7, oa, true, true}, ca, false, {{ioa, QIecSingleCommand{true, true, 3}, {}}}},
          p, addr + QByteArray::fromHex("8d"));
    check(QIecServices::generalInterrogation(ca, oa), p, zero + char(20));
    check(QIecServices::counterInterrogation(ca, {}, oa), p, zero + char(5));
    check(QIecServices::read(ca, ioa, oa), p, addr);
    const QIecCP56Time2a time{{0x34, 0x12, 5, 6, 7, 8, 25}};
    check(QIecServices::synchronizeClock(ca, time, oa), p, zero + QByteArray::fromHex("34120506070819"));
    check({122, {13, oa}, ca, false, {{ioa, QIecFileCall{7, 0, QIecFileQualifier::SelectFile}, {}}}},
          p, addr + QByteArray::fromHex("07000001"));
    check({125, {13, oa}, ca, false, {{ioa, QIecFileSegment{7, 1, QByteArray::fromHex("00ff42")}, {}}}},
          p, addr + QByteArray::fromHex("0700010300ff42"));
}
}

int main()
{
    for (quint8 cot : {1, 2})
        for (quint8 ca : {1, 2})
            for (quint8 ioa : {1, 2, 3})
                profile({cot, ca, ioa, 254});
    profile({2, 2, 3, 249});
}
