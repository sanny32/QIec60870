// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecfiletransfer.h>
#include <QtIec60870Core/qiecasducodec.h>
#include <utility>

namespace {
constexpr quint8 fileCause = 13;
constexpr quint8 selectFile = 1, requestFile = 2, deactivateFile = 3, requestSection = 6;
constexpr quint8 lastSection = 1, abortFile = 2, lastSegment = 3;
constexpr quint8 fileOk = 1, fileError = 2, sectionOk = 3, sectionError = 4;
constexpr quint8 checksumError = 0x20;
constexpr int maxRetries = 2;

quint8 checksum(const QByteArray &bytes)
{
    quint8 sum = 0;
    for (char byte : bytes)
        sum += quint8(byte);
    return sum;
}
}

QIecFileTransfer::QIecFileTransfer(Address address, QIecApplicationParameters parameters)
    : m_address(address), m_parameters(parameters)
{
}

void QIecFileTransfer::queue(quint8 type, const QIecInformationObject::Payload &payload)
{
    m_pending = QIecAsdu{type, {fileCause, m_address.originatorAddress}, m_address.commonAddress,
                         false, {{m_address.objectAddress, payload, {}}}};
}

void QIecFileTransfer::fail(const QString &message)
{
    m_error = message;
    m_state = State::Failed;
}

bool QIecFileTransfer::begin()
{
    if (m_state != State::Idle)
        return false;
    // Section ready is the largest fixed message (seven payload bytes).
    queue(121, QIecSectionReady{m_address.file, 1, 0, 0});
    const auto probe = QIecAsduCodec{}.encode(*m_pending, m_parameters, &m_error);
    m_pending.reset();
    if (!probe) {
        m_state = State::Failed;
        return false;
    }
    m_state = State::Active;
    return true;
}

bool QIecFileTransfer::request(quint32 maxBytes)
{
    if (!begin())
        return false;
    m_limit = maxBytes;
    queue(122, QIecFileCall{m_address.file, 0, selectFile});
    m_phase = Phase::FileReady;
    return true;
}

bool QIecFileTransfer::serve(const QByteArray &data, quint32 sectionSize)
{
    if (!begin())
        return false;
    if (!sectionSize || data.size() > 0xffffff || quint64(data.size()) > 255ull * sectionSize) {
        fail(QStringLiteral("Invalid section size or file exceeds 24-bit length or 255 sections"));
        return false;
    }
    m_serving = true;
    m_sectionSize = sectionSize;
    m_data = data;
    m_length = quint32(data.size());
    return true;
}

std::optional<QByteArray> QIecFileTransfer::receivedFile() const
{
    if (!m_serving && m_state == State::Completed)
        return m_data;
    return std::nullopt;
}

void QIecFileTransfer::cancel()
{
    if (m_state != State::Active)
        return;
    if (m_serving)
        queue(123, QIecLastSection{m_address.file, m_section, abortFile, 0});
    else
        queue(122, QIecFileCall{m_address.file, 0, deactivateFile});
    m_state = State::Cancelled;
}

void QIecFileTransfer::offerSection()
{
    m_position = 0;
    m_sectionSum = 0;
    m_sectionLength = qMin(m_sectionSize, m_length - m_offset);
    queue(121, QIecSectionReady{m_address.file, m_section, m_sectionLength, 0});
    m_phase = Phase::SectionCall;
}

bool QIecFileTransfer::handleCall(const QIecFileCall &call)
{
    if (call.qualifier == deactivateFile) {
        m_pending.reset();
        m_state = State::Cancelled;
    } else if (m_phase == Phase::Select && call.qualifier == selectFile && !call.section) {
        queue(120, QIecFileReady{m_address.file, m_length, 0});
        m_phase = Phase::FileCall;
    } else if (m_phase == Phase::FileCall && call.qualifier == requestFile && !call.section) {
        m_section = 1;
        offerSection();
    } else if (m_phase == Phase::SectionCall && call.qualifier == requestSection
               && call.section == m_section) {
        m_phase = Phase::Sending;
    } else {
        return false;
    }
    return true;
}

std::optional<QIecAsdu> QIecFileTransfer::takeOutgoing()
{
    if (!m_pending && m_state == State::Active && m_phase == Phase::Sending) {
        if (m_position < m_sectionLength) {
            const int overhead = 2 + m_parameters.causeOfTransmissionSize + m_parameters.commonAddressSize
                + m_parameters.informationObjectAddressSize + 4; // NOF, NOS, LOS
            const auto count = qMin(quint32(m_parameters.maxAsduSize - overhead),
                                    m_sectionLength - m_position);
            const auto bytes = m_data.mid(m_offset + m_position, count);
            m_sectionSum += checksum(bytes);
            m_position += count;
            queue(125, QIecFileSegment{m_address.file, m_section, bytes});
        } else {
            queue(123, QIecLastSection{m_address.file, m_section, lastSegment, m_sectionSum});
            m_phase = Phase::SectionAck;
        }
    }
    return std::exchange(m_pending, std::nullopt);
}

bool QIecFileTransfer::handleAck(const QIecFileAck &ack)
{
    const int code = ack.qualifier & 0x0f;
    if (m_phase == Phase::FileAck && (!ack.section || ack.section == m_section)) {
        if (ack.qualifier == fileOk)
            m_state = State::Completed;
        else if (code == fileError)
            fail(QStringLiteral("Remote file rejection"));
        else
            return false;
        return true;
    }
    if (m_phase != Phase::SectionAck || ack.section != m_section)
        return false;
    if (code == sectionError) {
        if (++m_retries <= maxRetries) {
            offerSection();
        } else {
            queue(123, QIecLastSection{m_address.file, m_section, abortFile, 0});
            fail(QStringLiteral("Section retry limit exceeded"));
        }
        return true;
    }
    if (ack.qualifier != sectionOk)
        return false;
    m_fileSum += m_sectionSum;
    m_offset += m_sectionLength;
    m_retries = 0;
    if (m_offset == m_length) {
        queue(123, QIecLastSection{m_address.file, m_section, lastSection, m_fileSum});
        m_phase = Phase::FileAck;
    } else {
        ++m_section;
        offerSection();
    }
    return true;
}

bool QIecFileTransfer::handleEnd(const QIecLastSection &end)
{
    if (end.qualifier == abortFile) {
        m_pending.reset();
        m_state = State::Cancelled;
        return true;
    }
    if (end.qualifier == lastSection && (m_phase == Phase::FileEnd
        || m_phase == Phase::SectionReady || m_phase == Phase::Receiving)) {
        if (end.section && end.section != m_section)
            return false;
        if (m_offset != m_length || m_phase == Phase::Receiving) {
            queue(124, QIecFileAck{m_address.file, end.section, fileError});
            fail(QStringLiteral("Incomplete file"));
        } else if (end.checksum != m_fileSum) {
            queue(124, QIecFileAck{m_address.file, end.section, fileError | checksumError});
            fail(QStringLiteral("File checksum mismatch"));
        } else {
            queue(124, QIecFileAck{m_address.file, end.section, fileOk});
            m_state = State::Completed;
        }
        return true;
    }
    if (m_phase != Phase::Receiving || end.qualifier != lastSegment || end.section != m_section)
        return false;

    if (m_position != m_sectionLength || end.checksum != m_sectionSum) {
        m_data.truncate(m_offset);
        if (++m_retries > maxRetries) {
            queue(122, QIecFileCall{m_address.file, 0, deactivateFile});
            fail(QStringLiteral("Section retry limit exceeded"));
        } else {
            queue(124, QIecFileAck{m_address.file, m_section, sectionError | checksumError});
            m_phase = Phase::SectionReady;
        }
        return true;
    }

    m_offset += m_sectionLength;
    m_fileSum += m_sectionSum;
    m_retries = 0;
    queue(124, QIecFileAck{m_address.file, m_section, sectionOk});
    m_phase = m_offset == m_length ? Phase::FileEnd : Phase::SectionReady;
    return true;
}

bool QIecFileTransfer::receive(const QIecAsdu &asdu)
{
    if (m_state != State::Active || asdu.typeId < 120 || asdu.typeId > 125
        || asdu.commonAddress != m_address.commonAddress || asdu.cause.code != fileCause
        || asdu.cause.originatorAddress != m_address.originatorAddress || asdu.cause.test
        || asdu.objects.size() != 1 || asdu.objects.first().address != m_address.objectAddress)
        return false;

    // Validate the type/payload pairing even for ASDUs supplied directly by callers.
    const auto &payload = asdu.objects.first().payload;
    if (!QIecAsduCodec{}.encode(asdu, m_parameters))
        return false;
    const auto matches = [this](const auto *v) { return v && v->file == m_address.file; };
    const auto *call = std::get_if<QIecFileCall>(&payload);
    const auto *end = std::get_if<QIecLastSection>(&payload);
    if (!asdu.cause.negative) {
        if (m_serving && matches(call) && call->qualifier == deactivateFile)
            return handleCall(*call);
        if (!m_serving && matches(end) && end->qualifier == abortFile)
            return handleEnd(*end);
    }
    if (m_pending)
        return false;
    if (asdu.cause.negative) {
        if (matches(call) && !m_serving) {
            fail(QStringLiteral("Remote file request rejected"));
            return true;
        }
        return false;
    }
    if (m_serving) {
        if (matches(call))
            return handleCall(*call);
        const auto *ack = std::get_if<QIecFileAck>(&payload);
        return matches(ack) && handleAck(*ack);
    }

    if (matches(end))
        return handleEnd(*end);
    if (m_phase == Phase::FileReady) {
        const auto *ready = std::get_if<QIecFileReady>(&payload);
        if (!matches(ready))
            return false;
        if (ready->qualifier & 0x80) {
            fail(QStringLiteral("Remote file not ready"));
        } else if (ready->length > m_limit) {
            queue(122, QIecFileCall{m_address.file, 0, deactivateFile});
            fail(QStringLiteral("File exceeds receive limit"));
        } else {
            m_length = ready->length;
            queue(122, QIecFileCall{m_address.file, 0, requestFile});
            m_phase = Phase::SectionReady;
        }
        return true;
    }
    if (m_phase == Phase::SectionReady) {
        const auto *ready = std::get_if<QIecSectionReady>(&payload);
        if (!matches(ready) || ready->section != m_section + (m_retries ? 0 : 1))
            return false;
        const auto remaining = m_length - m_offset;
        if ((ready->qualifier & 0x80) || ready->length > remaining
            || (!ready->length && remaining) || (ready->section == 255 && ready->length < remaining)
            || (m_retries && ready->length != m_sectionLength)) {
            queue(122, QIecFileCall{m_address.file, 0, deactivateFile});
            fail(QStringLiteral("Invalid or unavailable file section"));
            return true;
        }
        m_section = ready->section;
        m_sectionLength = ready->length;
        m_sectionSum = 0;
        m_position = 0;
        queue(122, QIecFileCall{m_address.file, m_section, requestSection});
        m_phase = Phase::Receiving;
        return true;
    }
    if (m_phase == Phase::Receiving) {
        const auto *segment = std::get_if<QIecFileSegment>(&payload);
        if (!matches(segment) || segment->section != m_section || segment->data.isEmpty()
            || segment->data.size() > m_sectionLength - m_position)
            return false;
        m_data.append(segment->data);
        m_position += quint32(segment->data.size());
        m_sectionSum += checksum(segment->data);
        return true;
    }
    return false;
}
