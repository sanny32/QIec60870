// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecfilesession.h>
#include <QtIec60870Core/qiecasdubuilder.h>
#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecasduvalidator.h>
#include <QtIec60870Core/qiecservices.h>
#include <utility>

namespace {
using T = QIecTypeId;
using C = QIecCause;
using Call = QIecFileQualifier;
using State = QIecFileTransfer::State;
constexpr quint8 lastEntry = 0x20;

QIecAsdu message(QIecFileTransfer::Address address, T type, const QIecInformationObject::Payload &payload)
{
    return {type, {C::FileTransfer, address.originatorAddress}, address.commonAddress, false,
            {{address.objectAddress, payload, {}}}};
}

const QIecFileCall *callOf(const QIecAsdu &a)
{
    return a.objects.isEmpty() ? nullptr : std::get_if<QIecFileCall>(&a.objects.first().payload);
}
}

QIecFileSession::QIecFileSession(QIecEndpoint &endpoint, quint16 station,
                                 QIecApplicationParameters parameters, QObject *parent)
    : QObject(parent), _endpoint(&endpoint), _station(station), _parameters(parameters),
      _timeout(this), _pump(this)
{
    _timeout.setSingleShot(true);
    _timeout.setTimerType(Qt::PreciseTimer);
    _timeout.setInterval(10000);
    _pump.setSingleShot(true);
    connect(&_timeout, &QTimer::timeout, this, [this] { abort(QStringLiteral("File operation timed out")); });
    connect(&_pump, &QTimer::timeout, this, &QIecFileSession::pump);
    connect(&endpoint, &QIecEndpoint::asduReceived, this, &QIecFileSession::receive);
    connect(&endpoint, &QIecEndpoint::opened, this, [this, &endpoint] { _endpoint = &endpoint; });
    connect(&endpoint, &QIecEndpoint::closed, this, &QIecFileSession::closed);
    connect(&endpoint, &QObject::destroyed, this, &QIecFileSession::closed);
}

bool QIecFileSession::setTimeout(int ms)
{
    if (ms <= 0 || isBusy())
        return false;
    _timeout.setInterval(ms);
    return true;
}

bool QIecFileSession::available(Address address) const
{
    return _endpoint && !isBusy() && _station && _station == address.commonAddress
        && _station < (_parameters.commonAddressSize == 1 ? 255 : 65535);
}

bool QIecFileSession::valid(const QIecAsdu &a) const
{
    QIecAsduValidator validator;
    validator.parameters = _parameters;
    return validator.validate(a);
}

void QIecFileSession::start(Phase phase, Address address)
{
    ++_id;
    _phase = phase;
    _address = address;
    _request = {};
    _transfer.reset();
    _directory.clear();
    _error.clear();
    _total = _reported = 0;
    _timeout.start();
}

void QIecFileSession::finish(const QString &error)
{
    if (!isBusy())
        return;
    _timeout.stop();
    _pump.stop();
    _listing.clear();
    _phase = Phase::Idle;
    _error = error;
    if (!error.isEmpty()) {
        _directory.clear();
        _transfer.reset();
    }
    emit finished(error.isEmpty());
}

void QIecFileSession::closed()
{
    _endpoint.clear();
    finish(QStringLiteral("Endpoint closed"));
}

void QIecFileSession::send(const QIecAsdu &a)
{
    if (_endpoint) {
        _timeout.start();
        const auto id = _id;
        if (!_endpoint->trySendAsdu(a) && id == _id)
            finish(QStringLiteral("Endpoint did not accept the file ASDU"));
    }
}

void QIecFileSession::abort(const QString &error)
{
    if (!isBusy())
        return;
    const auto id = _id;
    if (_phase == Phase::Incoming) {
        if (_request.typeId == T::F_FR_NA_1)
            send(message(_address, T::F_SC_NA_1, QIecFileCall{_address.file, 0, Call::DeactivateFile}));
        else if (_request.cause.code == C::Request && _request.typeId == T::F_SC_NA_1)
            send(QIecServices::unknownInformationObjectAddress(_request));
        else
            send(message(_address, T::F_FR_NA_1, QIecFileReady{_address.file, 0, 0x80}));
    } else if (_transfer && _transfer->state() == State::Active) {
        _transfer->cancel();
        if (const auto a = _transfer->takeOutgoing())
            send(*a);
    }
    if (id == _id)
        finish(error);
}

void QIecFileSession::cancel()
{
    abort(QStringLiteral("File operation cancelled"));
}

std::optional<QByteArray> QIecFileSession::receivedFile() const
{
    if (isBusy() || !_transfer)
        return std::nullopt;
    return _transfer->receivedFile();
}

bool QIecFileSession::startTransfer(QIecFileTransfer transfer)
{
    if (transfer.state() == State::Idle || transfer.state() == State::Failed) {
        _error = transfer.errorString();
        return false;
    }
    if (_phase != Phase::Incoming)
        start(Phase::Transfer, transfer.address());
    _error.clear();
    _phase = Phase::Transfer;
    _transfer = std::move(transfer);
    _timeout.start();
    _pump.start();
    return true;
}

bool QIecFileSession::request(Address address, QIODevice *destination, quint32 limit)
{
    if (!available(address))
        return false;
    QIecFileTransfer transfer(address, _parameters);
    if (destination && !transfer.setDestination(*destination))
        return false;
    transfer.request(limit);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::requestArchive(Address address, QIecCP56Time2a startTime, QIecCP56Time2a endTime,
                                    QIODevice *destination, quint32 limit)
{
    if (!available(address))
        return false;
    QIecFileTransfer transfer(address, _parameters);
    if (destination && !transfer.setDestination(*destination))
        return false;
    transfer.requestArchive(startTime, endTime, limit);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::offer(Address address, const QByteArray &data, quint32 sectionSize)
{
    if (!available(address))
        return false;
    QIecFileTransfer transfer(address, _parameters);
    transfer.offer(data, sectionSize);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::offer(Address address, QIODevice &source, quint32 length, quint32 sectionSize)
{
    if (!available(address))
        return false;
    QIecFileTransfer transfer(address, _parameters);
    transfer.offer(source, length, sectionSize);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::startCall(Address address, QIecFileQualifier qualifier)
{
    if (!available(address))
        return false;
    auto a = message(address, T::F_SC_NA_1, QIecFileCall{address.file, 0, qualifier});
    const bool directory = qualifier == Call::DefaultFileCall;
    if (directory)
        a.cause.code = C::Request;
    if (!valid(a))
        return false;
    start(directory ? Phase::Directory : Phase::Delete, address);
    _request = a;
    send(a);
    return true;
}

bool QIecFileSession::requestDirectory(Address address, int maxEntries)
{
    if (maxEntries <= 0 || isBusy())
        return false;
    _limit = maxEntries;
    return startCall(address, Call::DefaultFileCall);
}

bool QIecFileSession::requestDelete(Address address)
{
    return startCall(address, Call::DeleteStoredFile);
}

bool QIecFileSession::awaiting(quint64 id) const
{
    return _phase == Phase::Incoming && id == _id;
}

bool QIecFileSession::fileRequested(quint64 id) const
{
    if (!awaiting(id))
        return false;
    const auto *call = callOf(_request);
    return _request.typeId == T::F_SC_NB_1 || (call && call->qualifier == Call::SelectFile);
}

bool QIecFileSession::provideFile(quint64 id, const QByteArray &data, quint32 sectionSize)
{
    if (!fileRequested(id))
        return false;
    QIecFileTransfer transfer(_address, _parameters);
    transfer.offer(data, sectionSize);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::provideFile(quint64 id, QIODevice &source, quint32 length, quint32 sectionSize)
{
    if (!fileRequested(id))
        return false;
    QIecFileTransfer transfer(_address, _parameters);
    transfer.offer(source, length, sectionSize);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::acceptOffer(quint64 id, QIODevice *destination, quint32 limit)
{
    if (!awaiting(id) || _request.typeId != T::F_FR_NA_1)
        return false;
    QIecFileTransfer transfer(_address, _parameters);
    if (destination && !transfer.setDestination(*destination))
        return false;
    if (!transfer.accept(limit) || !transfer.receive(_request))
        return false;
    if (transfer.state() == State::Failed) {
        if (const auto reply = transfer.takeOutgoing())
            send(*reply);
        finish(transfer.errorString());
        return false;
    }
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::confirmDelete(quint64 id, bool deleted)
{
    const auto *call = callOf(_request);
    if (!awaiting(id) || !call || call->qualifier != Call::DeleteStoredFile)
        return false;
    send(message(_address, T::F_FR_NA_1, QIecFileReady{_address.file, 0, quint8(deleted ? 0 : 0x80)}));
    finish(deleted ? QString{} : QStringLiteral("Deletion refused"));
    return true;
}

bool QIecFileSession::reject(quint64 id)
{
    if (!awaiting(id))
        return false;
    abort(QStringLiteral("File request rejected"));
    return true;
}

bool QIecFileSession::provideDirectory(quint64 id, QList<QIecInformationObject> entries)
{
    if (!awaiting(id) || _request.typeId != T::F_SC_NA_1 || _request.cause.code != C::Request
        || entries.isEmpty())
        return false;
    QIecAsduBuilder builder(_parameters);
    builder.setTypeId(T::F_DR_TA_1);
    builder.setCommonAddress(_station);
    builder.setCause(QIecCauseOfTransmission{C::Request, _address.originatorAddress});
    for (qsizetype i = 0; i < entries.size(); ++i) {
        auto &object = entries[i];
        auto *entry = std::get_if<QIecDirectoryEntry>(&object.payload);
        if (!entry)
            return false;
        entry->status &= ~lastEntry;
        if (i == entries.size() - 1)
            entry->status |= lastEntry;
        builder.addObject(object);
    }
    auto frames = builder.build(&_error);
    if (!frames)
        return false;
    for (const auto &frame : std::as_const(*frames)) {
        if (!valid(frame))
            return false;
    }
    _listing = std::move(*frames);
    _phase = Phase::Listing;
    _pump.start();
    return true;
}

void QIecFileSession::receiveDirectory(const QIecAsdu &a)
{
    if (a.typeId != T::F_DR_TA_1 || a.cause.code != C::Request)
        return;
    if (a.objects.size() > _limit - _directory.size()) {
        finish(QStringLiteral("Directory entry limit exceeded"));
        return;
    }
    for (qsizetype i = 0; i < a.objects.size(); ++i) {
        const auto &obj = a.objects.at(i);
        const auto &entry = std::get<QIecDirectoryEntry>(obj.payload);
        _directory.append(obj);
        if (entry.status & lastEntry) {
            finish(i == a.objects.size() - 1 ? QString{} : QStringLiteral("Premature directory end flag"));
            return;
        }
    }
    _timeout.start();
}

void QIecFileSession::receive(const QIecAsdu &a)
{
    if (!_endpoint || a.typeId < T::F_FR_NA_1 || a.typeId > T::F_SC_NB_1
        || a.commonAddress != _station || a.cause.test || !valid(a))
        return;
    const auto &object = a.objects.first();
    if (isBusy() && a.cause.originatorAddress != _address.originatorAddress)
        return;
    if (a.cause.negative) {
        if (isBusy() && a.typeId == _request.typeId && object.address == _address.objectAddress
            && object.payload.index() == _request.objects.first().payload.index()) {
            auto mirrored = a;
            mirrored.cause = _request.cause;
            const QIecAsduCodec codec;
            if (codec.encode(mirrored, _parameters) == codec.encode(_request, _parameters))
                finish(QStringLiteral("Remote file service error %1").arg(a.cause.code));
        }
        return;
    }
    if (_phase == Phase::Directory) {
        receiveDirectory(a);
        return;
    }
    if (_phase == Phase::Delete) {
        if (a.typeId == T::F_FR_NA_1 && object.address == _address.objectAddress) {
            const auto &ready = std::get<QIecFileReady>(object.payload);
            if (ready.file == _address.file && !ready.length)
                finish(ready.qualifier & 0x80 ? QStringLiteral("Remote deletion rejected") : QString{});
        }
        return;
    }
    if (_phase == Phase::Transfer) {
        if (_transfer->receive(a)) {
            _timeout.start();
            _pump.start();
        }
        return;
    }
    const auto *call = callOf(a);
    if (isBusy()) {
        if (_phase != Phase::Incoming || a.cause.code != C::FileTransfer
            || object.address != _address.objectAddress)
            return;
        const auto *end = std::get_if<QIecLastSection>(&object.payload);
        if (_request.typeId == T::F_FR_NA_1
                ? end && end->qualifier == QIecLastQualifier::AbortFile && end->file == _address.file
                : call && call->qualifier == Call::DeactivateFile && call->file == _address.file)
            finish(QStringLiteral("Peer cancelled file operation"));
        return;
    }

    Address address{_station, object.address, 0, a.cause.originatorAddress};
    if (call && !call->section) {
        if (a.cause.code == C::Request ? call->qualifier != Call::DefaultFileCall
            : call->qualifier != Call::SelectFile && call->qualifier != Call::DeleteStoredFile)
            return;
        address.file = call->file;
    } else if (const auto *query = std::get_if<QIecQueryLog>(&object.payload)) {
        address.file = query->file;
    } else if (const auto *ready = std::get_if<QIecFileReady>(&object.payload)) {
        if (ready->qualifier & 0x80)
            return;
        address.file = ready->file;
    } else {
        return;
    }
    if (!available(address) || !isSignalConnected(QMetaMethod::fromSignal(&QIecFileSession::incomingRequest)))
        return;
    start(Phase::Incoming, address);
    _request = a;
    emit incomingRequest(_id, a);
}

void QIecFileSession::pump()
{
    // One ASDU per turn avoids recursive sends when the endpoint replies inline.
    const auto id = _id;
    if (_phase == Phase::Listing) {
        const auto frame = _listing.takeFirst();
        send(frame);
        if (_id == id && _phase == Phase::Listing) {
            if (_listing.isEmpty())
                finish();
            else
                _pump.start();
        }
        return;
    }
    if (_phase != Phase::Transfer)
        return;
    const auto frame = _transfer->takeOutgoing();
    if (frame) {
        if (frame->typeId == T::F_SC_NA_1 || frame->typeId == T::F_SC_NB_1)
            _request = *frame;
        send(*frame);
    }
    if (_id != id || _phase != Phase::Transfer)
        return;
    if (_reported != _transfer->transferredBytes() || _total != _transfer->totalBytes()) {
        _reported = _transfer->transferredBytes();
        _total = _transfer->totalBytes();
        emit progress(_reported, _total);
        if (_id != id || _phase != Phase::Transfer)
            return;
    }
    // Inline replies can queue a final rejection that still needs to be sent.
    if (_pump.isActive())
        return;
    if (_transfer->state() == State::Completed)
        finish();
    else if (_transfer->state() == State::Failed)
        finish(_transfer->errorString());
    else if (_transfer->state() == State::Cancelled)
        finish(QStringLiteral("Peer cancelled file transfer"));
    else if (frame)
        _pump.start();
}
