#include <QtIec60870Core/qiecasducodec.h>
#include <QtCore/QtEndian>
#include <cstring>
#include <limits>

namespace {
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);

enum class Kind {
    Single, Double, Normalized, Scaled, Floating, NormalizedWithoutQuality,
    SingleCommand, DoubleCommand, Interrogation
};

struct Format
{
    quint8 type;
    Kind kind;
    int payloadSize;
    int timeSize;

    bool isCommand() const
    {
        return kind == Kind::SingleCommand || kind == Kind::DoubleCommand
            || kind == Kind::Interrogation;
    }
};

const Format *formatFor(quint8 type)
{
    static constexpr Format formats[] = {
        {1, Kind::Single, 1, 0}, {2, Kind::Single, 1, 3},
        {3, Kind::Double, 1, 0}, {4, Kind::Double, 1, 3},
        {9, Kind::Normalized, 3, 0}, {10, Kind::Normalized, 3, 3},
        {11, Kind::Scaled, 3, 0}, {12, Kind::Scaled, 3, 3},
        {13, Kind::Floating, 5, 0}, {14, Kind::Floating, 5, 3},
        {21, Kind::NormalizedWithoutQuality, 2, 0},
        {30, Kind::Single, 1, 7}, {31, Kind::Double, 1, 7},
        {34, Kind::Normalized, 3, 7}, {35, Kind::Scaled, 3, 7},
        {36, Kind::Floating, 5, 7},
        {45, Kind::SingleCommand, 1, 0}, {46, Kind::DoubleCommand, 1, 0},
        {58, Kind::SingleCommand, 1, 7}, {59, Kind::DoubleCommand, 1, 7},
        {100, Kind::Interrogation, 1, 0}
    };
    for (const auto &format : formats) {
        if (format.type == type)
            return &format;
    }
    return nullptr;
}

std::nullopt_t fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return std::nullopt;
}

int headerSize(const QIecApplicationParameters &p)
{
    return 2 + p.causeOfTransmissionSize + p.commonAddressSize;
}

std::optional<int> wireSize(const Format &format, const QIecApplicationParameters &p,
                            qsizetype count, bool sequence, QString *error)
{
    if (count < 1 || count > 127 || (format.isCommand() && count != 1))
        return fail(error, QStringLiteral("Invalid ASDU object count"));
    if (sequence && (format.isCommand() || format.timeSize))
        return fail(error, QStringLiteral("SQ is forbidden for this ASDU type"));

    const int size = headerSize(p) + (sequence ? 1 : int(count)) * p.informationObjectAddressSize
        + int(count) * (format.payloadSize + format.timeSize);
    if (size > p.maxAsduSize)
        return fail(error, QStringLiteral("ASDU exceeds configured size limit"));
    return size;
}

bool fits(quint32 value, int width)
{
    return value < (1u << (8 * width));
}

void appendNumber(QByteArray &out, quint32 value, int width)
{
    const auto le = qToLittleEndian(value);
    out.append(reinterpret_cast<const char *>(&le), width);
}

quint32 readAddress(const uchar *&ptr, int width)
{
    quint32 value = 0;
    for (int i = 0; i < width; ++i)
        value |= quint32(*ptr++) << (8 * i);
    return value;
}

quint8 qualityBits(const QIecQuality &q)
{
    return q.overflow | (q.blocked << 4) | (q.substituted << 5)
        | (q.notTopical << 6) | (q.invalid << 7);
}

QIecQuality quality(quint8 bits)
{
    return {bool(bits & 1), bool(bits & 0x10), bool(bits & 0x20),
            bool(bits & 0x40), bool(bits & 0x80)};
}

bool writePayload(QByteArray &out, Kind kind, const QIecInformationObject::Payload &payload)
{
    switch (kind) {
    case Kind::Single: {
        const auto *v = std::get_if<QIecSinglePoint>(&payload);
        if (!v || v->quality.overflow)
            return false;
        out.append(char(qualityBits(v->quality) | v->value));
        break;
    }
    case Kind::Double: {
        const auto *v = std::get_if<QIecDoublePoint>(&payload);
        if (!v || v->quality.overflow || quint8(v->value) > 3)
            return false;
        out.append(char(qualityBits(v->quality) | quint8(v->value)));
        break;
    }
    case Kind::Normalized:
    case Kind::NormalizedWithoutQuality: {
        const auto *v = std::get_if<QIecNormalizedValue>(&payload);
        if (!v || (kind == Kind::NormalizedWithoutQuality && qualityBits(v->quality)))
            return false;
        appendNumber(out, quint16(v->rawValue), 2);
        if (kind == Kind::Normalized)
            out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::Scaled: {
        const auto *v = std::get_if<QIecScaledValue>(&payload);
        if (!v)
            return false;
        appendNumber(out, quint16(v->value), 2);
        out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::Floating: {
        const auto *v = std::get_if<QIecFloatValue>(&payload);
        if (!v)
            return false;
        quint32 bits;
        std::memcpy(&bits, &v->value, sizeof(bits));
        appendNumber(out, bits, 4);
        out.append(char(qualityBits(v->quality)));
        break;
    }
    case Kind::SingleCommand: {
        const auto *v = std::get_if<QIecSingleCommand>(&payload);
        if (!v || v->qualifier > 31)
            return false;
        out.append(char((v->select << 7) | (v->qualifier << 2) | v->value));
        break;
    }
    case Kind::DoubleCommand: {
        const auto *v = std::get_if<QIecDoubleCommand>(&payload);
        if (!v || v->qualifier > 31 || (v->value != QIecDoubleCommandState::Off
                                         && v->value != QIecDoubleCommandState::On))
            return false;
        out.append(char((v->select << 7) | (v->qualifier << 2) | quint8(v->value)));
        break;
    }
    case Kind::Interrogation: {
        const auto *v = std::get_if<QIecInterrogationCommand>(&payload);
        if (!v)
            return false;
        out.append(char(v->qualifier));
        break;
    }
    }
    return true;
}

bool readPayload(const uchar *ptr, Kind kind, QIecInformationObject::Payload &payload)
{
    const quint8 first = ptr[0];
    switch (kind) {
    case Kind::Single:
        if (first & 0x0e)
            return false;
        payload = QIecSinglePoint{bool(first & 1), quality(first & 0xf0)};
        break;
    case Kind::Double:
        if (first & 0x0c)
            return false;
        payload = QIecDoublePoint{QIecDoubleState(first & 3), quality(first & 0xf0)};
        break;
    case Kind::Normalized:
    case Kind::Scaled:
        if (ptr[2] & 0x0e)
            return false;
        if (kind == Kind::Normalized)
            payload = QIecNormalizedValue{qFromLittleEndian<qint16>(ptr), quality(ptr[2])};
        else
            payload = QIecScaledValue{qFromLittleEndian<qint16>(ptr), quality(ptr[2])};
        break;
    case Kind::NormalizedWithoutQuality:
        payload = QIecNormalizedValue{qFromLittleEndian<qint16>(ptr), {}};
        break;
    case Kind::Floating: {
        if (ptr[4] & 0x0e)
            return false;
        const auto bits = qFromLittleEndian<quint32>(ptr);
        QIecFloatValue v;
        std::memcpy(&v.value, &bits, sizeof(bits));
        v.quality = quality(ptr[4]);
        payload = v;
        break;
    }
    case Kind::SingleCommand:
        if (first & 2)
            return false;
        payload = QIecSingleCommand{bool(first & 1), bool(first & 0x80), quint8((first >> 2) & 31)};
        break;
    case Kind::DoubleCommand:
        if ((first & 3) == 0 || (first & 3) == 3)
            return false;
        payload = QIecDoubleCommand{QIecDoubleCommandState(first & 3), bool(first & 0x80),
                                    quint8((first >> 2) & 31)};
        break;
    case Kind::Interrogation:
        payload = QIecInterrogationCommand{first};
        break;
    }
    return true;
}

bool writeTime(QByteArray &out, const QIecInformationObject::Timestamp &time, int size)
{
    if (!size)
        return std::holds_alternative<std::monostate>(time);
    if (size == 3) {
        const auto *t = std::get_if<QIecCP24Time2a>(&time);
        if (!t)
            return false;
        out.append(reinterpret_cast<const char *>(t->bytes.data()), size);
    } else {
        const auto *t = std::get_if<QIecCP56Time2a>(&time);
        if (!t)
            return false;
        out.append(reinterpret_cast<const char *>(t->bytes.data()), size);
    }
    return true;
}
} // namespace

std::optional<QByteArray> QIecAsduCodec::encode(const QIecAsdu &asdu,
                                               const QIecApplicationParameters &p,
                                               QString *error) const
{
    if (error)
        error->clear();
    if (!p.isValid())
        return fail(error, QStringLiteral("Invalid application parameters"));
    const auto *format = formatFor(asdu.typeId);
    if (!format)
        return fail(error, QStringLiteral("Unsupported ASDU type %1").arg(asdu.typeId));
    const auto size = wireSize(*format, p, asdu.objects.size(), asdu.sequence, error);
    if (!size)
        return std::nullopt;

    const auto &cause = asdu.cause;
    if (cause.code > 63 || (p.causeOfTransmissionSize == 1 && cause.originatorAddress))
        return fail(error, QStringLiteral("Cause or originator does not fit COT"));
    if (!fits(asdu.commonAddress, p.commonAddressSize))
        return fail(error, QStringLiteral("Common address out of range"));

    QByteArray out;
    out.reserve(*size);
    out.append(char(asdu.typeId));
    out.append(char(asdu.objects.size() | (asdu.sequence << 7)));
    out.append(char(cause.code | (cause.negative << 6) | (cause.test << 7)));
    if (p.causeOfTransmissionSize == 2)
        out.append(char(cause.originatorAddress));
    appendNumber(out, asdu.commonAddress, p.commonAddressSize);

    for (qsizetype i = 0; i < asdu.objects.size(); ++i) {
        const auto &object = asdu.objects.at(i);
        if (!fits(object.address, p.informationObjectAddressSize)
            || (format->kind == Kind::Interrogation && object.address != 0))
            return fail(error, QStringLiteral("Invalid address at object %1").arg(i));
        if (!asdu.sequence || i == 0)
            appendNumber(out, object.address, p.informationObjectAddressSize);
        else if (object.address != asdu.objects.at(i - 1).address + 1)
            return fail(error, QStringLiteral("Nonconsecutive address at object %1").arg(i));

        if (!writePayload(out, format->kind, object.payload))
            return fail(error, QStringLiteral("Invalid payload at object %1").arg(i));
        if (!writeTime(out, object.timestamp, format->timeSize))
            return fail(error, QStringLiteral("Wrong timestamp type at object %1").arg(i));
    }
    return out;
}

std::optional<QIecAsdu> QIecAsduCodec::decode(QByteArrayView data,
                                             const QIecApplicationParameters &p,
                                             QString *error) const
{
    if (error)
        error->clear();
    if (!p.isValid())
        return fail(error, QStringLiteral("Invalid application parameters"));
    if (data.size() < headerSize(p))
        return fail(error, QStringLiteral("Truncated ASDU header"));

    const auto *ptr = reinterpret_cast<const uchar *>(data.data());
    QIecAsdu asdu;
    asdu.typeId = *ptr++;
    const auto *format = formatFor(asdu.typeId);
    if (!format)
        return fail(error, QStringLiteral("Unsupported ASDU type %1").arg(asdu.typeId));
    const quint8 vsq = *ptr++;
    asdu.sequence = vsq & 0x80;
    const int count = vsq & 0x7f;

    // All supported elements have fixed widths. Check the entire frame before reading any.
    const auto size = wireSize(*format, p, count, asdu.sequence, error);
    if (!size)
        return std::nullopt;
    if (data.size() != *size)
        return fail(error, QStringLiteral("Expected %1 ASDU bytes, got %2").arg(*size).arg(data.size()));

    const quint8 cause = *ptr++;
    asdu.cause.code = cause & 0x3f;
    asdu.cause.negative = cause & 0x40;
    asdu.cause.test = cause & 0x80;
    if (p.causeOfTransmissionSize == 2)
        asdu.cause.originatorAddress = *ptr++;
    asdu.commonAddress = quint16(readAddress(ptr, p.commonAddressSize));

    asdu.objects.reserve(count);
    for (int i = 0; i < count; ++i) {
        QIecInformationObject object;
        if (!asdu.sequence || i == 0)
            object.address = readAddress(ptr, p.informationObjectAddressSize);
        else
            object.address = asdu.objects.constLast().address + 1;
        if (!fits(object.address, p.informationObjectAddressSize)
            || (format->kind == Kind::Interrogation && object.address != 0))
            return fail(error, QStringLiteral("Invalid address at object %1").arg(i));

        if (!readPayload(ptr, format->kind, object.payload))
            return fail(error, QStringLiteral("Invalid payload at object %1").arg(i));
        ptr += format->payloadSize;
        if (format->timeSize == 3)
            std::memcpy(object.timestamp.emplace<QIecCP24Time2a>().bytes.data(), ptr, 3);
        else if (format->timeSize == 7)
            std::memcpy(object.timestamp.emplace<QIecCP56Time2a>().bytes.data(), ptr, 7);
        ptr += format->timeSize;
        asdu.objects.append(object);
    }
    return asdu;
}
