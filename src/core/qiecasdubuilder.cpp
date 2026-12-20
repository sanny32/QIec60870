// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasdubuilder.h>
#include <QtIec60870Core/qiecasducodec.h>
#include "qiecasduformat_p.h"
#include <limits>
#include <utility>

std::optional<QList<QIecAsdu>> QIecAsduBuilder::build(QString *error) const
{
    if (error)
        error->clear();
    const auto *format = QIecPrivate::formatFor(m_header.typeId);
    if (!format || !m_parameters.isValid() || m_objects.isEmpty()) {
        if (error)
            *error = QStringLiteral("Invalid ASDU type, parameters or empty object list");
        return std::nullopt;
    }

    // Choose the fewest frames, breaking ties by total wire size. Looking ahead
    // up to 127 objects avoids splitting a long run after an isolated address.
    struct Plan {
        qsizetype frames = std::numeric_limits<qsizetype>::max();
        qint64 bytes = 0;
        int count = 0;
        bool sequence = false;
    };
    const auto n = m_objects.size();
    QList<Plan> plans(n + 1);
    plans[n].frames = 0;
    const int header = 2 + m_parameters.causeOfTransmissionSize + m_parameters.commonAddressSize;
    const int ioa = m_parameters.informationObjectAddressSize;
    const int element = format->payloadSize + format->timeSize;
    const int limit = format->singleObjectOnly() ? 1 : 127;
    for (qsizetype i = n; i-- > 0;) {
        auto &best = plans[i];
        bool contiguous = true;
        for (int count = 1; count <= limit && i + count <= n; ++count) {
            const auto &object = m_objects.at(i + count - 1);
            if (count > 1 && object.address != m_objects.at(i + count - 2).address + 1)
                contiguous = false;
            if (format->requiresSequence() && !contiguous)
                break;
            const bool sq = format->requiresSequence()
                || (count > 1 && contiguous && format->allowsSequence());
            const int size = header + ioa * (sq ? 1 : count) + element * count;
            if (size > m_parameters.maxAsduSize)
                break;
            const auto &tail = plans.at(i + count);
            if (tail.frames + 1 < best.frames
                || (tail.frames + 1 == best.frames && tail.bytes + size < best.bytes))
                best = {tail.frames + 1, tail.bytes + size, count, sq};
        }
        if (!best.count) {
            if (error)
                *error = QStringLiteral("Object %1 exceeds the ASDU size limit").arg(i);
            return std::nullopt;
        }
    }

    QList<QIecAsdu> frames;
    frames.reserve(plans.first().frames);
    const QIecAsduCodec codec;
    for (qsizetype i = 0; i < n;) {
        const auto &plan = plans.at(i);
        auto frame = m_header;
        frame.sequence = plan.sequence;
        frame.objects = m_objects.mid(i, plan.count);
        // Also checks payload types, timestamps, addresses and variable segment length.
        if (!codec.encode(frame, m_parameters, error))
            return std::nullopt;
        frames.append(std::move(frame));
        i += plan.count;
    }
    return frames;
}
