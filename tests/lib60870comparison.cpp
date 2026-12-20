// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtCore/QDebug>
#include <cs101_information_objects.h>
#include <cstring>

namespace {
#define CHECK(expr) do { if (!(expr)) qFatal("Line %d: %s", __LINE__, #expr); } while (false)

template<class Object>
void add(CS101_ASDU asdu, Object object)
{
    CHECK(object);
    auto io = reinterpret_cast<InformationObject>(object);
    const bool added = CS101_ASDU_addInformationObject(asdu, io);
    InformationObject_destroy(io);
    CHECK(added);
}

// Construct the reference objects independently of the QIec60870 payload codec.
void populate(CS101_ASDU asdu, int type, int ioa)
{
    switch (type) {
    case M_SP_NA_1:
        add(asdu, SinglePointInformation_create(nullptr, ioa, true, 0x10));
        add(asdu, SinglePointInformation_create(nullptr, ioa + 1, false, 0));
        break;
    case M_ME_NB_1:
        add(asdu, MeasuredValueScaled_create(nullptr, ioa, -1234, 1));
        add(asdu, MeasuredValueScaled_create(nullptr, ioa + 3, 1234, 0));
        break;
    case M_ME_NC_1:
        add(asdu, MeasuredValueShort_create(nullptr, ioa, -1.5f, 0));
        break;
    case C_SC_NA_1:
        add(asdu, SingleCommand_create(nullptr, ioa, true, true, 3));
        break;
    case C_IC_NA_1:
        add(asdu, InterrogationCommand_create(nullptr, 0, 20));
        break;
    case C_CI_NA_1:
        add(asdu, CounterInterrogationCommand_create(nullptr, 0, 5));
        break;
    case C_RD_NA_1:
        add(asdu, ReadCommand_create(nullptr, ioa));
        break;
    case C_CS_NA_1: {
        sCP56Time2a time{{0x34, 0x12, 5, 6, 7, 8, 25}};
        add(asdu, ClockSynchronizationCommand_create(nullptr, 0, &time));
        break;
    }
    case F_SC_NA_1:
        add(asdu, FileCallOrSelect_create(nullptr, ioa, 7, 0, 1));
        break;
    case F_SG_NA_1: {
        uint8_t bytes[] = {0, 0xff, 0x42};
        add(asdu, FileSegment_create(nullptr, ioa, 7, 1, bytes, sizeof(bytes)));
        break;
    }
    default:
        qFatal("Missing lib60870-C case for type %d", type);
    }
}

QByteArray bytes(const sCS101_StaticASDU &frame)
{
    return QByteArray(reinterpret_cast<const char *>(frame.asdu), frame.asduHeaderLength + frame.payloadSize);
}
}

QByteArray compareLib60870(const QIecAsdu &a, QIecApplicationParameters p, const QByteArray &wire)
{
    sCS101_AppLayerParameters params{1, 1, p.causeOfTransmissionSize, a.cause.originatorAddress,
                                     p.commonAddressSize, p.informationObjectAddressSize, p.maxAsduSize};
    auto initialize = [&](sCS101_StaticASDU &frame) {
        return CS101_ASDU_initializeStatic(&frame, &params, a.sequence,
            static_cast<CS101_CauseOfTransmission>(a.cause.code), a.cause.originatorAddress,
            a.commonAddress, a.cause.test, a.cause.negative);
    };
    sCS101_StaticASDU reference{};
    populate(initialize(reference), a.typeId, int(a.objects.first().address));
    const auto encoded = bytes(reference);
    if (encoded != wire)
        qFatal("Type %d, COT/CA/IOA %d/%d/%d: lib60870-C %s, Qt %s", a.typeId, params.sizeOfCOT,
               params.sizeOfCA, params.sizeOfIOA, encoded.toHex().constData(), wire.toHex().constData());

    // Feed the Qt wire image into public static storage. getElement parses the
    // payload with the C library's own IOA, SQ and information object rules.
    sCS101_StaticASDU input{}, rebuilt{};
    auto reader = initialize(input);
    CHECK(wire.size() >= input.asduHeaderLength && wire.size() <= qsizetype(sizeof(input.encodedData)));
    std::memcpy(input.asdu, wire.constData(), size_t(wire.size()));
    input.payloadSize = int(wire.size()) - input.asduHeaderLength;
    CHECK(CS101_ASDU_getTypeID(reader) == a.typeId);
    CHECK(CS101_ASDU_getCA(reader) == a.commonAddress);
    CHECK(CS101_ASDU_getCOT(reader) == a.cause.code);
    CHECK(params.sizeOfCOT == 1 || CS101_ASDU_getOA(reader) == a.cause.originatorAddress);
    CHECK(CS101_ASDU_isTest(reader) == a.cause.test && CS101_ASDU_isNegative(reader) == a.cause.negative);
    CHECK(CS101_ASDU_isSequence(reader) == a.sequence);
    CHECK(CS101_ASDU_getNumberOfElements(reader) == a.objects.size());
    auto writer = initialize(rebuilt);
    for (int i = 0; i < a.objects.size(); ++i) {
        auto io = CS101_ASDU_getElement(reader, i);
        CHECK(io && InformationObject_getObjectAddress(io) == int(a.objects.at(i).address));
        add(writer, io);
    }
    CHECK(bytes(rebuilt) == wire);
    return encoded;
}
