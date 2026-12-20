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
    : _address(address), _parameters(parameters)
{
}

void QIecFileTransfer::queue(quint8 type, const QIecInformationObject::Payload &payload)
{
    _pending = QIecAsdu{type, {QIecCause::FileTransfer, _address.originatorAddress}, _address.commonAddress,
                         false, {{_address.objectAddress, payload, {}}}};
}

void QIecFileTransfer::fail(const QString &message)
{
    _error = message;
    _state = State::Failed;
}

bool QIecFileTransfer::begin()
{
    if (_state != State::Idle)
        return false;
    if (!_address.commonAddress || _address.commonAddress == (_parameters.commonAddressSize == 1 ? 255 : 65535)) {
        fail(QStringLiteral("Expected unicast file address"));
        return false;
    }
    // Section ready is the largest fixed message (seven payload bytes).
    queue(QIecTypeId::F_SR_NA_1, QIecSectionReady{_address.file, 1, 0, 0});
    const auto probe = QIecAsduCodec{}.encode(*_pending, _parameters, &_error);
    _pending.reset();
    if (!probe) {
        _state = State::Failed;
        return false;
    }
    _state = State::Active;
    return true;
}

bool QIecFileTransfer::setDestination(QIODevice &device)
{
    if (_state != State::Idle || !device.isWritable() || device.isTextModeEnabled())
        return false;
    _device = &device;
    _useDevice = true;
    return true;
}

bool QIecFileTransfer::accept(quint32 maxBytes)
{
    if (!begin())
        return false;
    if (_useDevice && (!_device || !_device->isWritable() || _device->isTextModeEnabled())) {
        fail(QStringLiteral("Destination unavailable"));
        return false;
    }
    _limit = maxBytes;
    _phase = Phase::FileReady;
    return true;
}

bool QIecFileTransfer::request(quint32 maxBytes)
{
    if (!accept(maxBytes))
        return false;
    queue(QIecTypeId::F_SC_NA_1, QIecFileCall{_address.file, 0, Call::SelectFile});
    return true;
}

bool QIecFileTransfer::requestArchive(QIecCP56Time2a start, QIecCP56Time2a end, quint32 maxBytes)
{
    if (!accept(maxBytes))
        return false;
    queue(QIecTypeId::F_SC_NB_1, QIecQueryLog{_address.file, start, end});
    QIecAsduValidator validator;
    validator.parameters = _parameters;
    if (!validator.validate(*_pending, &_error)) {
        _pending.reset();
        _state = State::Failed;
        return false;
    }
    return true;
}

bool QIecFileTransfer::beginSending(qint64 length, quint32 sectionSize)
{
    if (!begin())
        return false;
    if (_useDevice || !sectionSize || length < 0 || length > 0xffffff
        || quint64(length) > 255ull * sectionSize) {
        fail(QStringLiteral("Invalid sender configuration, length or section count"));
        return false;
    }
    _serving = true;
    _sectionSize = sectionSize;
    _length = quint32(length);
    return true;
}

bool QIecFileTransfer::serve(const QByteArray &data, quint32 sectionSize)
{
    if (!beginSending(data.size(), sectionSize))
        return false;
    _data = data;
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
    _device = &source;
    _useDevice = true;
    return true;
}

void QIecFileTransfer::announce()
{
    queue(QIecTypeId::F_FR_NA_1, QIecFileReady{_address.file, _length, 0});
    _phase = Phase::FileCall;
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
    _sectionBuffer.resize(_sectionLength);
    qint64 pos = 0;
    while (pos < _sectionLength) {
        if (!_device || !_device->isReadable() || _device->isTextModeEnabled())
            return false;
        const auto n = _device->read(_sectionBuffer.data() + pos, _sectionLength - pos);
        if (n <= 0)
            return false;
        pos += n;
    }
    return true;
}

bool QIecFileTransfer::writeSection()
{
    if (!_device || !_device->isWritable() || _device->isTextModeEnabled())
        return false;
    qsizetype pos = 0;
    while (pos < _sectionBuffer.size()) {
        if (!_device)
            return false;
        const auto n = _device->write(_sectionBuffer.constData() + pos, _sectionBuffer.size() - pos);
        if (n <= 0)
            return false;
        pos += n;
    }
    _sectionBuffer.clear();
    return true;
}

std::optional<QByteArray> QIecFileTransfer::receivedFile() const
{
    if (!_serving && !_useDevice && _state == State::Completed)
        return _data;
    return std::nullopt;
}

void QIecFileTransfer::cancel()
{
    if (_state != State::Active)
        return;
    if (_serving)
        queue(QIecTypeId::F_LS_NA_1, QIecLastSection{_address.file, _section, Last::AbortFile, 0});
    else
        queue(QIecTypeId::F_SC_NA_1, QIecFileCall{_address.file, 0, Call::DeactivateFile});
    _state = State::Cancelled;
}

void QIecFileTransfer::offerSection()
{
    _position = 0;
    _sectionSum = 0;
    _sectionLength = qMin(_sectionSize, _length - _offset);
    queue(QIecTypeId::F_SR_NA_1, QIecSectionReady{_address.file, _section, _sectionLength, 0});
    _phase = Phase::SectionCall;
}

bool QIecFileTransfer::handleCall(const QIecFileCall &call)
{
    if (call.qualifier == Call::DeactivateFile) {
        _pending.reset();
        _state = State::Cancelled;
    } else if (_phase == Phase::Select && call.qualifier == Call::SelectFile && !call.section) {
        announce();
    } else if (_phase == Phase::FileCall && call.qualifier == Call::RequestFile && !call.section) {
        _section = 1;
        offerSection();
    } else if (_phase == Phase::SectionCall && call.qualifier == Call::RequestSection
               && call.section == _section) {
        if (_useDevice && !_retries && !readSection()) {
            ioFailure(QStringLiteral("Cannot read the complete file section"));
            return true;
        }
        _phase = Phase::Sending;
    } else {
        return false;
    }
    return true;
}

std::optional<QIecAsdu> QIecFileTransfer::takeOutgoing()
{
    if (!_pending && _state == State::Active && _phase == Phase::Sending) {
        if (_position < _sectionLength) {
            const int overhead = 2 + _parameters.causeOfTransmissionSize + _parameters.commonAddressSize
                + _parameters.informationObjectAddressSize + 4; // NOF, NOS, LOS
            const auto count = qMin(quint32(_parameters.maxAsduSize - overhead),
                                    _sectionLength - _position);
            const auto bytes = _useDevice ? _sectionBuffer.mid(_position, count)
                                           : _data.mid(_offset + _position, count);
            _sectionSum += checksum(bytes);
            _position += count;
            _progress = qMax(_progress, _offset + _position);
            queue(QIecTypeId::F_SG_NA_1, QIecFileSegment{_address.file, _section, bytes});
        } else {
            queue(QIecTypeId::F_LS_NA_1, QIecLastSection{_address.file, _section, Last::EndOfSection, _sectionSum});
            _phase = Phase::SectionAck;
        }
    }
    return std::exchange(_pending, std::nullopt);
}

bool QIecFileTransfer::handleAck(const QIecFileAck &ack)
{
    const int code = ack.qualifier & 0x0f;
    if (_phase == Phase::FileAck && (!ack.section || ack.section == _section)) {
        if (ack.qualifier == Ack::FileAccepted)
            _state = State::Completed;
        else if (code == Ack::FileRejected)
            fail(QStringLiteral("Remote file rejection"));
        else
            return false;
        return true;
    }
    if (_phase != Phase::SectionAck || ack.section != _section)
        return false;
    if (code == Ack::SectionRejected) {
        if (++_retries <= maxRetries) {
            offerSection();
        } else {
            queue(QIecTypeId::F_LS_NA_1, QIecLastSection{_address.file, _section, Last::AbortFile, 0});
            fail(QStringLiteral("Section retry limit exceeded"));
        }
        return true;
    }
    if (ack.qualifier != Ack::SectionAccepted)
        return false;
    _fileSum += _sectionSum;
    _offset += _sectionLength;
    _retries = 0;
    if (_offset == _length) {
        queue(QIecTypeId::F_LS_NA_1, QIecLastSection{_address.file, _section, Last::EndOfFile, _fileSum});
        _phase = Phase::FileAck;
    } else {
        ++_section;
        offerSection();
    }
    return true;
}

bool QIecFileTransfer::handleEnd(const QIecLastSection &end)
{
    if (end.qualifier == Last::AbortFile) {
        _pending.reset();
        _state = State::Cancelled;
        return true;
    }
    if (end.qualifier == Last::EndOfFile && (_phase == Phase::FileEnd
        || _phase == Phase::SectionReady || _phase == Phase::Receiving)) {
        if (end.section && end.section != _section)
            return false;
        if (_offset != _length || _phase == Phase::Receiving) {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{_address.file, end.section, Ack::FileRejected});
            fail(QStringLiteral("Incomplete file"));
        } else if (end.checksum != _fileSum) {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{_address.file, end.section, Ack::FileRejected | checksumError});
            fail(QStringLiteral("File checksum mismatch"));
        } else {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{_address.file, end.section, Ack::FileAccepted});
            _state = State::Completed;
        }
        return true;
    }
    if (_phase != Phase::Receiving || end.qualifier != Last::EndOfSection || end.section != _section)
        return false;

    if (_position != _sectionLength || end.checksum != _sectionSum) {
        if (_useDevice)
            _sectionBuffer.clear();
        else
            _data.truncate(_offset);
        if (++_retries > maxRetries) {
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{_address.file, 0, Call::DeactivateFile});
            fail(QStringLiteral("Section retry limit exceeded"));
        } else {
            queue(QIecTypeId::F_AF_NA_1, QIecFileAck{_address.file, _section, Ack::SectionRejected | checksumError});
            _phase = Phase::SectionReady;
        }
        return true;
    }

    if (_useDevice && !writeSection()) {
        ioFailure(QStringLiteral("Cannot write the complete file section"));
        return true;
    }
    _offset += _sectionLength;
    _fileSum += _sectionSum;
    _retries = 0;
    queue(QIecTypeId::F_AF_NA_1, QIecFileAck{_address.file, _section, Ack::SectionAccepted});
    _phase = _offset == _length ? Phase::FileEnd : Phase::SectionReady;
    return true;
}

bool QIecFileTransfer::receive(const QIecAsdu &asdu)
{
    if (_state != State::Active || asdu.typeId < QIecTypeId::F_FR_NA_1
        || asdu.typeId > QIecTypeId::F_SG_NA_1
        || asdu.commonAddress != _address.commonAddress || asdu.cause.code != QIecCause::FileTransfer
        || asdu.cause.originatorAddress != _address.originatorAddress || asdu.cause.test
        || asdu.objects.size() != 1 || asdu.objects.first().address != _address.objectAddress)
        return false;

    // Validate the type/payload pairing even for ASDUs supplied directly by callers.
    const auto &payload = asdu.objects.first().payload;
    if (!QIecAsduCodec{}.encode(asdu, _parameters))
        return false;
    const auto matches = [this](const auto *v) { return v && v->file == _address.file; };
    const auto *call = std::get_if<QIecFileCall>(&payload);
    const auto *end = std::get_if<QIecLastSection>(&payload);
    if (!asdu.cause.negative) {
        if (_serving && matches(call) && call->qualifier == Call::DeactivateFile)
            return handleCall(*call);
        if (!_serving && matches(end) && end->qualifier == Last::AbortFile)
            return handleEnd(*end);
    }
    if (_pending)
        return false;
    if (asdu.cause.negative) {
        if (matches(call) && !_serving) {
            fail(QStringLiteral("Remote file request rejected"));
            return true;
        }
        return false;
    }
    if (_serving) {
        if (matches(call))
            return handleCall(*call);
        const auto *ack = std::get_if<QIecFileAck>(&payload);
        return matches(ack) && handleAck(*ack);
    }

    if (matches(end))
        return handleEnd(*end);
    if (_phase == Phase::FileReady) {
        const auto *ready = std::get_if<QIecFileReady>(&payload);
        if (!matches(ready))
            return false;
        if (ready->qualifier & 0x80) {
            fail(QStringLiteral("Remote file not ready"));
        } else if (ready->length > _limit) {
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{_address.file, 0, Call::DeactivateFile});
            fail(QStringLiteral("File exceeds receive limit"));
        } else {
            _length = ready->length;
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{_address.file, 0, Call::RequestFile});
            _phase = Phase::SectionReady;
        }
        return true;
    }
    if (_phase == Phase::SectionReady) {
        const auto *ready = std::get_if<QIecSectionReady>(&payload);
        if (!matches(ready) || ready->section != _section + (_retries ? 0 : 1))
            return false;
        const auto remaining = _length - _offset;
        if ((ready->qualifier & 0x80) || ready->length > remaining
            || (!ready->length && remaining) || (ready->section == 255 && ready->length < remaining)
            || (_retries && ready->length != _sectionLength)) {
            queue(QIecTypeId::F_SC_NA_1, QIecFileCall{_address.file, 0, Call::DeactivateFile});
            fail(QStringLiteral("Invalid or unavailable file section"));
            return true;
        }
        _section = ready->section;
        _sectionLength = ready->length;
        _sectionSum = 0;
        _position = 0;
        queue(QIecTypeId::F_SC_NA_1, QIecFileCall{_address.file, _section, Call::RequestSection});
        _phase = Phase::Receiving;
        return true;
    }
    if (_phase == Phase::Receiving) {
        const auto *segment = std::get_if<QIecFileSegment>(&payload);
        if (!matches(segment) || segment->section != _section || segment->data.isEmpty()
            || segment->data.size() > _sectionLength - _position)
            return false;
        (_useDevice ? _sectionBuffer : _data).append(segment->data);
        _position += quint32(segment->data.size());
        _progress = qMax(_progress, _offset + _position);
        _sectionSum += checksum(segment->data);
        return true;
    }
    return false;
}
