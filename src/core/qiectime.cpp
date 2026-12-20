// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiectime.h>

std::optional<QIecCP16Time2a> QIecCP16Time2a::fromMilliseconds(int ms)
{
    if (ms < 0 || ms >= 60000)
        return std::nullopt;
    return QIecCP16Time2a{{quint8(ms), quint8(ms >> 8)}};
}

int QIecCP16Time2a::milliseconds() const
{
    return bytes[0] | (bytes[1] << 8);
}

bool QIecCP16Time2a::isValid() const
{
    return milliseconds() < 60000;
}

std::optional<QIecCP24Time2a> QIecCP24Time2a::fromTime(QTime time, bool invalid)
{
    if (!time.isValid())
        return std::nullopt;
    const auto ms = QIecCP16Time2a::fromMilliseconds(time.second() * 1000 + time.msec());
    return QIecCP24Time2a{{ms->bytes[0], ms->bytes[1], quint8(time.minute() | (invalid << 7))}};
}

bool QIecCP24Time2a::hasValidFields() const
{
    return (bytes[2] & 0x7f) < 60 && QIecCP16Time2a{{bytes[0], bytes[1]}}.isValid();
}

QTime QIecCP24Time2a::toTime(int hour) const
{
    if (!isValid())
        return {};
    const int ms = QIecCP16Time2a{{bytes[0], bytes[1]}}.milliseconds();
    return QTime(hour, bytes[2], ms / 1000, ms % 1000);
}

QDateTime QIecCP24Time2a::toDateTime(const QDateTime &reference) const
{
    if (!reference.isValid() || !isValid())
        return {};
    const auto time = reference.time();
    int delta = time.msecsTo(toTime(time.hour()));
    if (delta > 1800000)
        delta -= 3600000;
    else if (delta < -1800000)
        delta += 3600000;
    return reference.addMSecs(delta);
}

std::optional<QIecCP56Time2a> QIecCP56Time2a::fromDateTime(const QDateTime &dt, bool invalid)
{
    const auto date = dt.date();
    if (!dt.isValid() || date.year() < 2000 || date.year() > 2099)
        return std::nullopt;
    const auto time = QIecCP24Time2a::fromTime(dt.time(), invalid);
    return QIecCP56Time2a{{time->bytes[0], time->bytes[1], time->bytes[2],
                           quint8(dt.time().hour() | (dt.isDaylightTime() << 7)),
                           quint8(date.day() | (date.dayOfWeek() << 5)),
                           quint8(date.month()), quint8(date.year() - 2000)}};
}

bool QIecCP56Time2a::hasValidFields() const
{
    const QDate date(2000 + bytes[6], bytes[5], bytes[4] & 31);
    const int weekday = bytes[4] >> 5;
    const QIecCP24Time2a time{{bytes[0], bytes[1], bytes[2]}};
    return time.hasValidFields() && (bytes[3] & 0x7f) < 24 && bytes[6] < 100
        && date.isValid() && (!weekday || weekday == date.dayOfWeek());
}

QDateTime QIecCP56Time2a::toDateTime(const QTimeZone &zone) const
{
    if (!isValid() || !zone.isValid())
        return {};
    const QDate date(2000 + bytes[6], bytes[5], bytes[4] & 31);
    const QIecCP24Time2a shortTime{{bytes[0], bytes[1], bytes[2]}};
    const QTime time = shortTime.toTime(bytes[3] & 31);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    using Resolution = QDateTime::TransitionResolution;
    const QDateTime dt(date, time, zone, isSummerTime() ? Resolution::PreferDaylightSaving
                                                        : Resolution::PreferStandard);
#else
    const QDateTime dt(date, time, zone);
#endif
    // A time in a DST gap may have been normalized by Qt.
    return dt.date() == date && dt.time() == time ? dt : QDateTime{};
}

bool QIecCP56Time2a::isFresh(const QDateTime &reference, qint64 maxAgeMs, qint64 futureToleranceMs) const
{
    if (!reference.isValid() || maxAgeMs < 0 || futureToleranceMs < 0)
        return false;
    const auto dt = toDateTime(reference.timeZone());
    if (!dt.isValid())
        return false;
    const auto age = dt.msecsTo(reference);
    return age >= -futureToleranceMs && age <= maxAgeMs;
}
