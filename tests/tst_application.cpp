// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasdubuilder.h>
#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecasduvalidator.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QDebug>

namespace {
#define CHECK(expr) do { if (!(expr)) qFatal("Line %d: %s", __LINE__, #expr); } while (false)
using T = QIecTypeId;
using C = QIecCause;
using Validator = QIecAsduValidator;
using Direction = Validator::Direction;
using Profile = Validator::Profile;
const QIecAsduCodec codec;
const QDateTime reference(QDate(2024, 2, 29), QTime(23, 59, 59, 999), QTimeZone::utc());

void testEnums()
{
    static_assert(T::M_SP_NA_1 == 1 && T::F_SC_NB_1 == 127);
    static_assert(C::UnknownInformationObjectAddress == 47);
    CHECK(QMetaEnum::fromType<T>().keyCount() == 67);
    CHECK(QIec::toString(T::M_ME_NC_1) == "M_ME_NC_1");
    CHECK(QIec::toString(C::InterrogatedByGroup16) == "InterrogatedByGroup16");
    CHECK(QIec::toString(QIecQualifierOfInterrogation::Group1) == "Group1");
    CHECK(QIec::toString(QIecQualifierOfParameter::Threshold) == "Threshold");
    CHECK(QIec::toString(QIecQualifierOfCommand::LongPulse) == "LongPulse");
    CHECK(QIec::toString(QIecFileQualifier::RequestSection) == "RequestSection");
    CHECK(QIec::toString(T(201)) == "Unknown(201)");
    QIecAsdu a;
    a.typeId = T::C_IC_NA_1;
    a.cause.code = C::Activation;
    CHECK(a.type() == T::C_IC_NA_1 && a.cause.value() == C::Activation);
}

void testTime()
{
    CHECK(!QIecCP16Time2a::fromMilliseconds(-1));
    CHECK(!QIecCP16Time2a::fromMilliseconds(60000));
    const auto ms = QIecCP16Time2a::fromMilliseconds(59999);
    CHECK(ms && ms->bytes[0] == 0x5f && ms->bytes[1] == 0xea && ms->milliseconds() == 59999);
    CHECK(!QIecCP24Time2a::fromTime(QTime{}));
    const auto shortTag = QIecCP24Time2a::fromTime(reference.time());
    CHECK(shortTag && shortTag->toTime(23) == reference.time());
    CHECK(!shortTag->toTime(24).isValid());
    CHECK(shortTag->toDateTime(reference.addSecs(1)) == reference);
    const auto midnight = QIecCP24Time2a::fromTime(QTime(0, 0));
    CHECK(midnight && midnight->toDateTime(reference) == reference.addMSecs(1));
    CHECK(!midnight->toDateTime({}).isValid());
    CHECK(!QIecCP24Time2a::fromTime(QTime(0, 0), true)->isValid());

    const auto stamp = QIecCP56Time2a::fromDateTime(reference);
    CHECK(stamp && stamp->toDateTime() == reference);
    const std::array<quint8, 7> expected{0x5f, 0xea, 59, 23, 0x9d, 2, 24};
    CHECK(stamp->bytes == expected);
    CHECK(!QIecCP56Time2a::fromDateTime({}));
    CHECK(!QIecCP56Time2a::fromDateTime(reference.addYears(-25)));
    CHECK(!QIecCP56Time2a::fromDateTime(reference.addYears(76)));
    CHECK(stamp->isFresh(reference.addMSecs(10), 10));
    CHECK(!stamp->isFresh(reference.addMSecs(11), 10));
    CHECK(!stamp->isFresh(reference.addMSecs(-1), 10));
    CHECK(stamp->isFresh(reference.addMSecs(-1), 10, 1));
    auto invalid = *stamp;
    invalid.bytes[2] |= 0x80;
    CHECK(invalid.hasValidFields() && invalid.isInvalid() && !invalid.toDateTime().isValid());
    for (const auto index : {0, 1, 2, 3, 4, 5, 6}) {
        auto malformed = *stamp;
        malformed.bytes[index] = 0xff;
        CHECK(!malformed.hasValidFields());
    }
    auto date = *stamp;
    date.bytes[4] = 29; // Weekday omitted.
    CHECK(date.isValid());
    date.bytes[6] = 23;
    CHECK(!date.isValid());
    date = *stamp;
    date.bytes[4] ^= 0x20;
    CHECK(!date.isValid());

    const QTimeZone berlin("Europe/Berlin");
    if (berlin.isValid()) {
        const auto summer = reference.addMonths(5).toTimeZone(berlin);
        const auto local = QIecCP56Time2a::fromDateTime(summer);
        CHECK(local && local->isSummerTime() && local->toDateTime(berlin) == summer);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        const QDateTime fold(QDate(2024, 10, 27), QTime(0, 30), QTimeZone::utc());
        for (int hour : {0, 1}) {
            const auto dt = fold.addSecs(hour * 3600).toTimeZone(berlin);
            CHECK(QIecCP56Time2a::fromDateTime(dt)->toDateTime(berlin) == dt);
        }
#endif
    }
}

void testBuilder()
{
    QIecAsduBuilder builder;
    builder.setTypeId(T::M_SP_NA_1);
    builder.setCommonAddress(7);
    builder.setCause(QIecCauseOfTransmission{C::Spontaneous, 3, false, true});
    QString error;
    CHECK(!builder.build(&error) && !error.isEmpty());
    for (int i = 0; i < 255; ++i)
        builder.addObject(100 + i, QIecSinglePoint{bool(i % 2), {}});
    auto frames = builder.build(&error);
    CHECK(frames && frames->size() == 3 && error.isEmpty());
    int index = 0;
    for (const auto &frame : *frames) {
        CHECK(frame.objects.size() <= 127 && frame.commonAddress == 7);
        CHECK(frame.cause.test && frame.cause.originatorAddress == 3);
        CHECK(frame.sequence || frame.objects.size() == 1);
        const auto wire = codec.encode(frame, {});
        CHECK(wire);
        const auto decoded = codec.decode(*wire, {});
        CHECK(decoded);
        for (const auto &o : decoded->objects) {
            CHECK(o.address == quint32(100 + index));
            CHECK(std::get<QIecSinglePoint>(o.payload).value == bool(index % 2));
            ++index;
        }
    }
    CHECK(index == 255);
    builder.addObject(400, QIecDoublePoint{});
    CHECK(!builder.build(&error) && !error.isEmpty());
    builder.clearObjects();
    builder.setCause(C::Spontaneous);
    builder.addObject(1, QIecSinglePoint{});
    builder.addObject(3, QIecSinglePoint{});
    frames = builder.build();
    CHECK(frames && frames->size() == 1 && !frames->first().sequence);

    QIecAsduBuilder compact({1, 1, 1, 9});
    compact.setTypeId(T::M_SP_NA_1);
    compact.setCommonAddress(1);
    compact.setCause(C::Spontaneous);
    for (int address : {1, 10, 11, 12, 13})
        compact.addObject(address, QIecSinglePoint{});
    frames = compact.build();
    CHECK(frames && frames->size() == 2 && frames->last().sequence);
    CHECK(frames->last().objects.size() == 4);
    compact.addObject(256, QIecSinglePoint{});
    CHECK(!compact.build());

    builder.clearObjects();
    builder.setTypeId(T::M_ME_NC_1);
    for (int i = 0; i < 49; ++i)
        builder.addObject(i, QIecFloatValue{1.5f, {}});
    frames = builder.build();
    CHECK(frames && frames->size() == 2);
    for (const auto &frame : *frames)
        CHECK(frame.objects.size() <= 48 && codec.encode(frame, {}));

    builder.clearObjects();
    builder.setTypeId(T::C_SC_NA_1);
    builder.setCause(C::Activation);
    for (int i : {1, 2})
        builder.addObject(i, QIecSingleCommand{});
    frames = builder.build();
    CHECK(frames && frames->size() == 2 && !frames->first().sequence);

    const auto time = *QIecCP56Time2a::fromDateTime(reference);
    builder.clearObjects();
    builder.setTypeId(T::F_DR_TA_1);
    builder.setCause(C::Request);
    for (int i : {1, 2, 4})
        builder.addObject(i, QIecDirectoryEntry{}, time);
    frames = builder.build();
    CHECK(frames && frames->size() == 2 && frames->first().sequence && frames->last().sequence);
    builder.clearObjects();
    builder.setTypeId(T::M_SP_TB_1);
    builder.setCause(C::Spontaneous);
    for (int i : {1, 2})
        builder.addObject(i, QIecSinglePoint{}, time);
    frames = builder.build();
    CHECK(frames && frames->size() == 1 && !frames->first().sequence);
    builder.clearObjects();
    builder.setTypeId(T::F_SG_NA_1);
    builder.addObject(1, QIecFileSegment{1, 1, QByteArray(237, 'a')});
    CHECK(!builder.build());
}

void testValidator()
{
    Validator v;
    QString error;
    auto request = QIecServices::generalInterrogation(0xffff);
    v.profile = Profile::Iec104;
    v.direction = Direction::Control;
    CHECK(v.validate(request, &error) && error.isEmpty());
    v.direction = Direction::Monitor;
    CHECK(!v.validate(request, &error) && !error.isEmpty());
    CHECK(!v.validate(QIecServices::activationConfirmation(request)));
    CHECK(v.validate(QIecServices::activationConfirmation(request, false, 1), &error));
    CHECK(error.isEmpty());
    v.direction = Direction::Control;
    CHECK(!v.validate(QIecServices::read(0xffff, 1)));
    CHECK(!v.validate(QIecServices::generalInterrogation(0)));
    CHECK(!v.validate(QIecServices::test(1)));
    CHECK(!v.validate(QIecServices::delayAcquisition(1, 200)));
    CHECK(!v.validate(QIecServices::counterInterrogation(1, {6})));
    CHECK(!v.validate(QIecServices::resetProcess(1, 3)));
    v.parameters = {1, 1, 1};
    CHECK(!v.validate(QIecServices::generalInterrogation(1)));
    v.profile = Profile::Iec101;
    CHECK(v.validate(QIecServices::test(1)));
    CHECK(v.validate(QIecServices::generalInterrogation(255)));
    CHECK(!v.validate(QIecServices::read(255, 1)));
    request = QIecServices::generalInterrogation(1);
    request.objects[0].payload = QIecInterrogationCommand{36};
    CHECK(v.validate(request));
    request.objects[0].payload = QIecInterrogationCommand{37};
    CHECK(codec.encode(request, v.parameters) && !v.validate(request));
    request.objects[0].payload = QIecReadCommand{};
    CHECK(!v.validate(request));

    v.direction = Direction::Monitor;
    QIecAsdu a{T::M_SP_NA_1, {C::Spontaneous}, 1, false, {{1, QIecSinglePoint{}, {}}}};
    CHECK(v.validate(a));
    a.cause.code = C::InterrogatedByGroup16;
    CHECK(v.validate(a));
    a.cause.code = C::CounterGeneral;
    CHECK(!v.validate(a));
    a.cause.code = C::Activation;
    CHECK(!v.validate(a));
    a.cause.code = C::Spontaneous;
    a.cause.negative = true;
    CHECK(!v.validate(a));
    a.cause.negative = false;
    a.typeId = T::M_SP_TA_1;
    a.objects[0].timestamp = QIecCP24Time2a{{1, 0, 0x80}};
    CHECK(v.validate(a)); // IV is meaningful for telemetry.
    a.objects[0].timestamp = QIecCP24Time2a{{1, 0, 60}};
    CHECK(!v.validate(a));
    a.objects[0].timestamp = QIecCP24Time2a{};
    v.parameters = {};
    v.profile = Profile::Iec104;
    CHECK(!v.validate(a));
    v.direction = Direction::Control;
    const auto tag = *QIecCP56Time2a::fromDateTime(reference);
    auto timed = QIecServices::timedTest(1, 123, tag);
    CHECK(v.validate(timed));
    v.profile = Profile::Iec101;
    CHECK(!v.validate(timed));
    v.profile = Profile::Iec104;
    v.maxCommandAgeMs = 100;
    CHECK(!v.validate(timed));
    v.referenceTime = reference.addMSecs(100);
    CHECK(v.validate(timed));
    v.referenceTime = reference.addMSecs(101);
    CHECK(!v.validate(timed));
    CHECK(v.validate(QIecServices::synchronizeClock(1, tag)));
    v.referenceTime = reference.addMSecs(-1);
    CHECK(!v.validate(timed));
    v.futureToleranceMs = 1;
    CHECK(v.validate(timed));
    timed.objects[0].timestamp = *QIecCP56Time2a::fromDateTime(reference, true);
    CHECK(!v.validate(timed));
    QIecAsdu command{T::C_SC_NA_1, {C::Activation}, 1, false, {{5, QIecSingleCommand{}, {}}}};
    CHECK(v.validate(command));
    command.objects[0].payload = QIecSingleCommand{true, false, 4};
    CHECK(!v.validate(command));
    command.typeId = T::P_ME_NA_1;
    command.objects[0].payload = QIecNormalizedParameter{1, 0xc1};
    CHECK(v.validate(command));
    command.objects[0].payload = QIecNormalizedParameter{1, 5};
    CHECK(!v.validate(command));
    command.typeId = T::P_AC_NA_1;
    command.objects[0].payload = QIecParameterActivation{1};
    CHECK(!v.validate(command));
    command.objects[0].address = 0;
    CHECK(v.validate(command));
    command.typeId = T::F_SC_NB_1;
    command.cause.code = C::FileTransfer;
    const auto later = *QIecCP56Time2a::fromDateTime(reference.addSecs(1));
    command.objects[0].payload = QIecQueryLog{1, later, tag};
    CHECK(!v.validate(command));
    command.objects[0].payload = QIecQueryLog{1, tag, later};
    CHECK(v.validate(command));
}

void testResponses()
{
    using namespace QIecServices;
    auto a = generalInterrogation(42, 3);
    a.cause.test = true;
    const auto check = [&](const QIecAsdu &reply, int code, bool negative) {
        CHECK(reply.cause.code == code && reply.cause.negative == negative);
        auto expected = QByteArray::fromHex("64 01 86 03 2a00 000000 14");
        expected[2] = char(code | 0x80 | (negative ? 0x40 : 0));
        CHECK(codec.encode(reply, {}) == expected);
        CHECK(Validator{}.validate(reply));
    };
    check(activationConfirmation(a), 7, false);
    check(activationConfirmation(a, true), 7, true);
    check(deactivation(a), 8, false);
    check(deactivationConfirmation(deactivation(a)), 9, false);
    check(deactivationConfirmation(a, true), 9, true);
    check(activationTermination(a), 10, false);
    check(unknownTypeId(a), 44, true);
    check(unknownCause(a), 45, true);
    check(unknownCommonAddress(a), 46, true);
    check(unknownInformationObjectAddress(a), 47, true);
    CHECK(a.cause.code == 6 && !a.cause.negative);
    const auto raw = QByteArray::fromHex("f1 81 86 03 2a00 010203 00ff");
    CHECK(!codec.decode(raw, {}));
    CHECK(errorResponse(raw, C::UnknownTypeId) == QByteArray::fromHex("f1 81 ec 03 2a00 010203 00ff"));
    CHECK(errorResponse(QByteArray::fromHex("f101060102ff"), C::UnknownCause, {1, 1, 1})
          == QByteArray::fromHex("f1016d0102ff"));
    CHECK(!errorResponse(raw, C::Activation));
    CHECK(!errorResponse(raw.left(5), C::UnknownTypeId));
    CHECK(!errorResponse(raw, C::UnknownTypeId, {2, 2, 3, 10}));
}
} // namespace

int main()
{
    testEnums();
    testTime();
    testBuilder();
    testValidator();
    testResponses();
}
