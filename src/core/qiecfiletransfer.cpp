// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecfiletransfer.h>
#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecasduvalidator.h>
#include <utility>

namespace {
using Call = QIecFileQualifier;
using Last = QIecLastQualifier;
using Ack = QIecAckQualifier;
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
    m_pending = QIecAsdu{type, {QIecCause::FileTransfer, m_address.originatorAddress}, m_address.commonAddress,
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
    if (!m_address.commonAddress || m_address.commonAddress == (m_parameters.commonAddressSize == 1 ? 255 : 65535)) {
        fail(QStringLiteral("Expected unicast file address"));
        return false;
    }
    // Section ready is the largest fixed message (seven payload bytes).
    queue(QIecTypeId::F_SR_NA_1, QIecSectionReady{m_address.file, 1, 0, 0});
    const auto probe = QIecAsduCodec{}.encode(*m_pending, m_parameters, &m_error);
    m_pending.reset();
    if (!probe) {
        m_state = State::Failed;
        return false;
    }
    m_state = State::Active;
    return true;
}

bool QIecFileTransfer::setDestination(QIODevice &device)
{
    if (m_state != State::Idle || !device.isWritable() || device.isTextModeEnabled())
        return false;
    m_device = &device;
    m_useDevice = true;
    return true;
}

bool QIecFileTransfer::accept(quint32 maxBytes)
{
    if (!begin())
        return false;
    if (m_useDevice && (!m_device || !m_device->isWritable() || m_device->isTextModeEnabled())) {
        fail(QStringLiteral("Destination unavailable"));
        return false;
    }
    m_limit = maxBytes;
    m_phase = Phase::FileReady;
    return true;
}

bool QIecFileTransfer::request(quint32 maxBytes)
{
    if (!accept(maxBytes))
        return false;
    queue(QIecTypeId::F_SC_NA_1, QIecFileCall{m_address.file, 0, Call::SelectFile});
    return true;
}

bool QIecFileTransfer::requestArchive(QIecCP56Time2a start, QIecCP56Time2a end, quint32 maxBytes)
{
    if (!accept(maxBytes))
        return false;
    queue(QIecTypeId::F_SC_NB_1, QIecQueryLog{m_address.file, start, end});
    QIecAsduValidator validator;
    validator.parameters = m_parameters;
    if (!validator.validate(*m_pending, &m_error)) {
        m_pending.reset();
        m_state = State::Failed;
        return false;
    }
    return true;
}

bool QIecFileTransfer::beginSending(qint64 length, quint32 sectionSize)
{
    if (!begin())
        return false;
    if (m_useDevice || !sectionSize || length < 0 || length > 0xffffff
        || quint64(length) > 255ull * sectionSize) {
        fail(QStringLiteral("Invalid sender configuration, length or section count"));
        return false;
    }
    m_serving = true;
    m_sectionSize = sectionSize;
    m_length = quint32(length);
    return true;
}

bool QIecFileTransfer::serve(const QByteArray &data, quint32 sectionSize)
{
    if (!beginSending(data.size(), sectionSize))
        return false;
    m_data = data;
    return true;
}

bool QIecFileTransfer::serve(QIODevice &source, quint32 length, quint32 sectionSize)
{
    if (!beginSending(length, sectionSize))
        return false;
    if (!source.isReadable() || source.isTextModeEnabled()) {
        fail(QStringLiteral("Expected an open binary source"));
        return false;
    }
    m_device = &source;
    m_useDevice = true;
    return true;
}

void QIecFileTransfer::announce()
{
    queue(QIecTypeId::F_FR_NA_1, QIecFileReady{m_address.file, m_length, 0});
    m_phase = Phase::FileCall;
}

bool QIecFileTransfer::offer(const QByteArray &data, quint32 sectionSize)
{
    if (!serve(data, sectionSize))
        return false;
    announce();
    return true;
}

bool QIecFileTransfer::offer(QIODevice &source, quint32 length, quint32 sectionSize)
{
    if (!serve(source, length, sectionSize))
        return false;
    announce();
    return true;
}

void QIecFileTransfer::ioFailure(const QString &message)
{
    cancel();
    fail(message);
}

bool QIecFileTransfer::readSection()
{
    // Keep the current section for retransmission, even on a sequential device.
    m_sectionBuffer.resize(m_sectionLength);
    qint64 pos = 0;
    while (pos < m_sectionLength) {
        if (!m_device || !m_device->isReadable() || m_device->isTextModeEnabled())
            return false;
        const auto n = m_device->read(m_sectionBuffer.data() + pos, m_sectionLength - pos);
        if (n <= 0)
            return false;
        pos += n;
    }
    return true;
}

bool QIecFileTransfer::writeSection()
{
    if (!m_device || !m_device->isWritable() || m_device->isTextModeEnabled())
        return false;
    qsizetype pos = 0;
    while (pos < m_sectionBuffer.size()) {
        if (!m_device)
            return false;
        const auto n = m_device->write(m_sectionBuffer.constData() + pos, m_sectionBuffer.size() - pos);
        if (n <= 0)
            return false;
        pos += n;
    }
    m_sectionBuffer.clear();
    return true;
}

std::optional<QByteArray> QIecFileTransfer::receivedFile() const
{
    if (!m_serving && !m_useDevice && m_state == State::Completed)
        return m_data;
    return std::nullopt;
}

void QIecFileTransfer::cancel()
{
    if (m_state != State::Active)
        return;
    if (m_serving)
        queue(QIecTypeId::F_LS_NA_1, QIecLastSection{m_address.file, m_section, Last::AbortFile, 0});
    else
        queue(QIecTypeId::F_SC_NA_1, QIecFileCall{m_address.file, 0, Call::DeactivateFile});
    m_state = State::Cancelled;
}

void QIecFileTransfer::offerSection()
{
    m_position = 0;
    m_sectionSum = 0;
    m_sectionLength = qMin(m_sectionSize, m_length - m_offset);
    queue(QIecTypeId::F_SR_NA_1, QIecSectionReady{m_address.file, m_section, m_sectionLength, 0});
    m_phase = Phase::SectionCall;
}

bool QIecFileTransfer::handleCall(const QIecFileCall &call)
{
    if (call.qualifier == Call::DeactivateFile) {
        m_pending.reset();
        m_state = State::Cancelled;
    } else if (m_phase == Phase::Select && call.qualifier == Call::SelectFile && !call.section) {
        announce();
    } else if (m_phase == Phase::FileCall && call.qualifier == Call::RequestFile && !call.section) {
        m_section = 1;
        offerSection();
    } else if (m_phase == Phase::SectionCall && call.qualifier == Call::RequestSection
               && call.section == m_section) {
        if (m_useDevice && !m_retries && !readSection()) {
            ioFailure(QStringLiteral("Cannot read the complete file section"));
            return true;
        }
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
            const auto bytes = m_useDevice ? m_sectionBuffer.mid(m_position, count)
                                           : m_data.mid(m_offset + m_position, count);
            m_sectionSum += checksum(bytes);
            m_position += count;
            m_progress = qMax(m_progress, m_offset + m_position);
            queue(QIecTypeId::F_SG_NA_1, QIecFileSegment{m_address.file, m_section, bytes});
        } else {
            queue(QIecTypeId::F_LS_NA_1, QIecLastSection{m_address.file, m_section, Last::EndOfSection, m_sectionSum});
            m_phase = Phase::SectionAck;
        }
    }
    return std::exchange(m_pending, std::nullopt);
}

bool QIecFileTransfer::handleAck(const QIecFileAck &ack)
{
    const int code = ack.qualifier & 0x0f;
    if (m_phase == Phase::FileAck && (!ack.section || ack.section == m_section)) {
        if (ack.qualifier == Ack::FileAccepted)
            m_state = State::Completed;
        else if (code == Ack::FileRejected)
            fail(QStringLiteral("Remote file rejection"));
        else
            return false;
        return true;
    }
    if (m_phase != Phase::SectionAck || ack.section != m_section)
        return false;
    if (code == Ack::SectionRejected) {
        if (++m_retries <= maxRetries) {
            offerSection();
        } else {
            queue(QIecTypeId::F_LS_NA_1, QIecLastSection{m_address.file, m_section, Last::AbortFile, 0});
            fail(QStringLiteral("Section retry limit exceeded"));
        }
        return true;
    }
    if (ack.qualifier != Ack::SectionAccepted)
        return false;
    m_fileSum += m_sectionSum;
    m_offset += m_sectionLength;
    m_retries = 0;
    if (m_offset == m_length) {
        queue(QIecTypeId::F_LS_NA_1, QIecLastSection{m_address.file, m_section, Last::EndOfFile, m_fileSum});
        m_phase = Phase::FileAck;
    } else {
        ++m_section;
        offerSection();
    }
    return true;
}

bool QIecFileTransfer::handleEnd(const QIecLastSection &end)
{
    if (end.qualifier == Last::AbortFile) {
        m_pending.reset();
        m_state = State::Cancelled;
        return true;
    }
    if (end.qualifier == Last::EndOfFile && (m_phase == Phase::FileEnd
        || m_phase == Phase::SectionReady || m_phase == Phase::Receiving)) {
        if (end.section && end.section != m_section)
            return false;
        if (m_offset != m_length || m_phase == Phase::Receiving) {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{m_address.file, end.section, Ack::FileRejected});
            fail(QStringLiteral("Incomplete file"));
        } else if (end.checksum != m_fileSum) {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{m_address.file, end.section, Ack::FileRejected | checksumError});
            fail(QStringLiteral("File checksum mismatch"));
        } else {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{m_address.file, end.section, Ack::FileAccepted});
            m_state = State::Completed;
        }
        return true;
    }
    if (m_phase != Phase::Receiving || end.qualifier != Last::EndOfSection || end.section != m_section)
        return false;

    if (m_position != m_sectionLength || end.checksum != m_sectionSum) {
        if (m_useDevice)
            m_sectionBuffer.clear();
        else
            m_data.truncate(m_offset);
        if (++m_retries > maxRetries) {
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{m_address.file, 0, Call::DeactivateFile});
            fail(QStringLiteral("Section retry limit exceeded"));
        } else {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{m_address.file, m_section, Ack::SectionRejected | checksumError});
            m_phase = Phase::SectionReady;
        }
        return true;
    }

    if (m_useDevice && !writeSection()) {
        ioFailure(QStringLiteral("Cannot write the complete file section"));
        return true;
    }
    m_offset += m_sectionLength;
    m_fileSum += m_sectionSum;
    m_retries = 0;
    queue(QIecTypeId::F_AF_NA_1, QIecFileAck{m_address.file, m_section, Ack::SectionAccepted});
    m_phase = m_offset == m_length ? Phase::FileEnd : Phase::SectionReady;
    return true;
}

bool QIecFileTransfer::receive(const QIecAsdu &asdu)
{
    if (m_state != State::Active || asdu.typeId < QIecTypeId::F_FR_NA_1
        || asdu.typeId > QIecTypeId::F_SG_NA_1
        || asdu.commonAddress != m_address.commonAddress || asdu.cause.code != QIecCause::FileTransfer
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
        if (m_serving && matches(call) && call->qualifier == Call::DeactivateFile)
            return handleCall(*call);
        if (!m_serving && matches(end) && end->qualifier == Last::AbortFile)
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
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{m_address.file, 0, Call::DeactivateFile});
            fail(QStringLiteral("File exceeds receive limit"));
        } else {
            m_length = ready->length;
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{m_address.file, 0, Call::RequestFile});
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
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{m_address.file, 0, Call::DeactivateFile});
            fail(QStringLiteral("Invalid or unavailable file section"));
            return true;
        }
        m_section = ready->section;
        m_sectionLength = ready->length;
        m_sectionSum = 0;
        m_position = 0;
        queue(QIecTypeId::F_SC_NA_1, QIecFileCall{m_address.file, m_section, Call::RequestSection});
        m_phase = Phase::Receiving;
        return true;
    }
    if (m_phase == Phase::Receiving) {
        const auto *segment = std::get_if<QIecFileSegment>(&payload);
        if (!matches(segment) || segment->section != m_section || segment->data.isEmpty()
            || segment->data.size() > m_sectionLength - m_position)
            return false;
        (m_useDevice ? m_sectionBuffer : m_data).append(segment->data);
        m_position += quint32(segment->data.size());
        m_progress = qMax(m_progress, m_offset + m_position);
        m_sectionSum += checksum(segment->data);
        return true;
    }
    return false;
}
