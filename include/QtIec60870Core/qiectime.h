// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QTimeZone>
#include <array>
#include <optional>

struct QIecCP16Time2a
{
    std::array<quint8, 2> bytes{};

    static std::optional<QIecCP16Time2a> fromMilliseconds(int ms);
    int milliseconds() const;
    bool isValid() const;
};

struct QIecCP24Time2a
{
    std::array<quint8, 3> bytes{};

    static std::optional<QIecCP24Time2a> fromTime(QTime time, bool invalid = false);
    bool hasValidFields() const;
    bool isInvalid() const { return bytes[2] & 0x80; }
    bool isValid() const { return hasValidFields() && !isInvalid(); }
    QTime toTime(int hour) const;
    // Resolve the missing hour and date to the occurrence closest to reference.
    QDateTime toDateTime(const QDateTime &reference) const;
};

struct QIecCP56Time2a
{
    std::array<quint8, 7> bytes{};

    // The two-digit year uses 2000–2099. No time zone is carried on the wire.
    static std::optional<QIecCP56Time2a> fromDateTime(const QDateTime &dateTime, bool invalid = false);
    bool hasValidFields() const;
    bool isInvalid() const { return bytes[2] & 0x80; }
    bool isSummerTime() const { return bytes[3] & 0x80; }
    bool isValid() const { return hasValidFields() && !isInvalid(); }
    QDateTime toDateTime(const QTimeZone &zone = QTimeZone::utc()) const;
    bool isFresh(const QDateTime &reference, qint64 maxAgeMs, qint64 futureToleranceMs = 0) const;
};
