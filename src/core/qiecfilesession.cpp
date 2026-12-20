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
    : QObject(parent), m_endpoint(&endpoint), m_station(station), m_parameters(parameters),
      m_timeout(this), m_pump(this)
{
    m_timeout.setSingleShot(true);
    m_timeout.setTimerType(Qt::PreciseTimer);
    m_timeout.setInterval(10000);
    m_pump.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { abort(QStringLiteral("File operation timed out")); });
    connect(&m_pump, &QTimer::timeout, this, &QIecFileSession::pump);
    connect(&endpoint, &QIecEndpoint::asduReceived, this, &QIecFileSession::receive);
    connect(&endpoint, &QIecEndpoint::closed, this, &QIecFileSession::closed);
    connect(&endpoint, &QObject::destroyed, this, &QIecFileSession::closed);
}

bool QIecFileSession::setTimeout(int ms)
{
    if (ms <= 0 || isBusy())
        return false;
    m_timeout.setInterval(ms);
    return true;
}

bool QIecFileSession::available(Address address) const
{
    return m_endpoint && !isBusy() && m_station && m_station == address.commonAddress
        && m_station < (m_parameters.commonAddressSize == 1 ? 255 : 65535);
}

bool QIecFileSession::valid(const QIecAsdu &a) const
{
    QIecAsduValidator validator;
    validator.parameters = m_parameters;
    return validator.validate(a);
}

void QIecFileSession::start(Phase phase, Address address)
{
    ++m_id;
    m_phase = phase;
    m_address = address;
    m_request = {};
    m_transfer.reset();
    m_directory.clear();
    m_error.clear();
    m_total = m_reported = 0;
    m_timeout.start();
}

void QIecFileSession::finish(const QString &error)
{
    if (!isBusy())
        return;
    m_timeout.stop();
    m_pump.stop();
    m_listing.clear();
    m_phase = Phase::Idle;
    m_error = error;
    if (!error.isEmpty()) {
        m_directory.clear();
        m_transfer.reset();
    }
    emit finished(error.isEmpty());
}

void QIecFileSession::closed()
{
    m_endpoint.clear();
    finish(QStringLiteral("Endpoint closed"));
}

void QIecFileSession::send(const QIecAsdu &a)
{
    if (m_endpoint) {
        m_timeout.start();
        m_endpoint->sendAsdu(a);
    }
}

void QIecFileSession::abort(const QString &error)
{
    if (!isBusy())
        return;
    const auto id = m_id;
    if (m_phase == Phase::Incoming) {
        if (m_request.typeId == T::F_FR_NA_1)
            send(message(m_address, T::F_SC_NA_1, QIecFileCall{m_address.file, 0, Call::DeactivateFile}));
        else if (m_request.cause.code == C::Request && m_request.typeId == T::F_SC_NA_1)
            send(QIecServices::unknownInformationObjectAddress(m_request));
        else
            send(message(m_address, T::F_FR_NA_1, QIecFileReady{m_address.file, 0, 0x80}));
    } else if (m_transfer && m_transfer->state() == State::Active) {
        m_transfer->cancel();
        if (const auto a = m_transfer->takeOutgoing())
            send(*a);
    }
    if (id == m_id)
        finish(error);
}

void QIecFileSession::cancel()
{
    abort(QStringLiteral("File operation cancelled"));
}

std::optional<QByteArray> QIecFileSession::receivedFile() const
{
    if (isBusy() || !m_transfer)
        return std::nullopt;
    return m_transfer->receivedFile();
}

bool QIecFileSession::startTransfer(QIecFileTransfer transfer)
{
    if (transfer.state() == State::Idle || transfer.state() == State::Failed) {
        m_error = transfer.errorString();
        return false;
    }
    if (m_phase != Phase::Incoming)
        start(Phase::Transfer, transfer.address());
    m_error.clear();
    m_phase = Phase::Transfer;
    m_transfer = std::move(transfer);
    m_timeout.start();
    m_pump.start();
    return true;
}

bool QIecFileSession::request(Address address, QIODevice *destination, quint32 limit)
{
    if (!available(address))
        return false;
    QIecFileTransfer transfer(address, m_parameters);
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
    QIecFileTransfer transfer(address, m_parameters);
    if (destination && !transfer.setDestination(*destination))
        return false;
    transfer.requestArchive(startTime, endTime, limit);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::offer(Address address, const QByteArray &data, quint32 sectionSize)
{
    if (!available(address))
        return false;
    QIecFileTransfer transfer(address, m_parameters);
    transfer.offer(data, sectionSize);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::offer(Address address, QIODevice &source, quint32 length, quint32 sectionSize)
{
    if (!available(address))
        return false;
    QIecFileTransfer transfer(address, m_parameters);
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
    m_request = a;
    send(a);
    return true;
}

bool QIecFileSession::requestDirectory(Address address, int maxEntries)
{
    if (maxEntries <= 0 || isBusy())
        return false;
    m_limit = maxEntries;
    return startCall(address, Call::DefaultFileCall);
}

bool QIecFileSession::requestDelete(Address address)
{
    return startCall(address, Call::DeleteStoredFile);
}

bool QIecFileSession::awaiting(quint64 id) const
{
    return m_phase == Phase::Incoming && id == m_id;
}

bool QIecFileSession::fileRequested(quint64 id) const
{
    if (!awaiting(id))
        return false;
    const auto *call = callOf(m_request);
    return m_request.typeId == T::F_SC_NB_1 || (call && call->qualifier == Call::SelectFile);
}

bool QIecFileSession::provideFile(quint64 id, const QByteArray &data, quint32 sectionSize)
{
    if (!fileRequested(id))
        return false;
    QIecFileTransfer transfer(m_address, m_parameters);
    transfer.offer(data, sectionSize);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::provideFile(quint64 id, QIODevice &source, quint32 length, quint32 sectionSize)
{
    if (!fileRequested(id))
        return false;
    QIecFileTransfer transfer(m_address, m_parameters);
    transfer.offer(source, length, sectionSize);
    return startTransfer(std::move(transfer));
}

bool QIecFileSession::acceptOffer(quint64 id, QIODevice *destination, quint32 limit)
{
    if (!awaiting(id) || m_request.typeId != T::F_FR_NA_1)
        return false;
    QIecFileTransfer transfer(m_address, m_parameters);
    if (destination && !transfer.setDestination(*destination))
        return false;
    if (!transfer.accept(limit) || !transfer.receive(m_request))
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
    const auto *call = callOf(m_request);
    if (!awaiting(id) || !call || call->qualifier != Call::DeleteStoredFile)
        return false;
    send(message(m_address, T::F_FR_NA_1, QIecFileReady{m_address.file, 0, quint8(deleted ? 0 : 0x80)}));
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
    if (!awaiting(id) || m_request.typeId != T::F_SC_NA_1 || m_request.cause.code != C::Request
        || entries.isEmpty())
        return false;
    QIecAsduBuilder builder(m_parameters);
    builder.setTypeId(T::F_DR_TA_1);
    builder.setCommonAddress(m_station);
    builder.setCause(QIecCauseOfTransmission{C::Request, m_address.originatorAddress});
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
    auto frames = builder.build(&m_error);
    if (!frames)
        return false;
    for (const auto &frame : std::as_const(*frames)) {
        if (!valid(frame))
            return false;
    }
    m_listing = std::move(*frames);
    m_phase = Phase::Listing;
    m_pump.start();
    return true;
}

void QIecFileSession::receiveDirectory(const QIecAsdu &a)
{
    if (a.typeId != T::F_DR_TA_1 || a.cause.code != C::Request)
        return;
    if (a.objects.size() > m_limit - m_directory.size()) {
        finish(QStringLiteral("Directory entry limit exceeded"));
        return;
    }
    for (qsizetype i = 0; i < a.objects.size(); ++i) {
        const auto &obj = a.objects.at(i);
        const auto &entry = std::get<QIecDirectoryEntry>(obj.payload);
        m_directory.append(obj);
        if (entry.status & lastEntry) {
            finish(i == a.objects.size() - 1 ? QString{} : QStringLiteral("Premature directory end flag"));
            return;
        }
    }
    m_timeout.start();
}

void QIecFileSession::receive(const QIecAsdu &a)
{
    if (!m_endpoint || a.typeId < T::F_FR_NA_1 || a.typeId > T::F_SC_NB_1
        || a.commonAddress != m_station || a.cause.test || !valid(a))
        return;
    const auto &object = a.objects.first();
    if (isBusy() && a.cause.originatorAddress != m_address.originatorAddress)
        return;
    if (a.cause.negative) {
        if (isBusy() && a.typeId == m_request.typeId && object.address == m_address.objectAddress
            && object.payload.index() == m_request.objects.first().payload.index()) {
            auto mirrored = a;
            mirrored.cause = m_request.cause;
            const QIecAsduCodec codec;
            if (codec.encode(mirrored, m_parameters) == codec.encode(m_request, m_parameters))
                finish(QStringLiteral("Remote file service error %1").arg(a.cause.code));
        }
        return;
    }
    if (m_phase == Phase::Directory) {
        receiveDirectory(a);
        return;
    }
    if (m_phase == Phase::Delete) {
        if (a.typeId == T::F_FR_NA_1 && object.address == m_address.objectAddress) {
            const auto &ready = std::get<QIecFileReady>(object.payload);
            if (ready.file == m_address.file && !ready.length)
                finish(ready.qualifier & 0x80 ? QStringLiteral("Remote deletion rejected") : QString{});
        }
        return;
    }
    if (m_phase == Phase::Transfer) {
        if (m_transfer->receive(a)) {
            m_timeout.start();
            m_pump.start();
        }
        return;
    }
    const auto *call = callOf(a);
    if (isBusy()) {
        if (m_phase != Phase::Incoming || a.cause.code != C::FileTransfer
            || object.address != m_address.objectAddress)
            return;
        const auto *end = std::get_if<QIecLastSection>(&object.payload);
        if (m_request.typeId == T::F_FR_NA_1
                ? end && end->qualifier == QIecLastQualifier::AbortFile && end->file == m_address.file
                : call && call->qualifier == Call::DeactivateFile && call->file == m_address.file)
            finish(QStringLiteral("Peer cancelled file operation"));
        return;
    }

    Address address{m_station, object.address, 0, a.cause.originatorAddress};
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
    m_request = a;
    emit incomingRequest(m_id, a);
}

void QIecFileSession::pump()
{
    // One ASDU per turn avoids recursive sends when the endpoint replies inline.
    const auto id = m_id;
    if (m_phase == Phase::Listing) {
        const auto frame = m_listing.takeFirst();
        send(frame);
        if (m_id == id && m_phase == Phase::Listing) {
            if (m_listing.isEmpty())
                finish();
            else
                m_pump.start();
        }
        return;
    }
    if (m_phase != Phase::Transfer)
        return;
    const auto frame = m_transfer->takeOutgoing();
    if (frame) {
        if (frame->typeId == T::F_SC_NA_1 || frame->typeId == T::F_SC_NB_1)
            m_request = *frame;
        send(*frame);
    }
    if (m_id != id || m_phase != Phase::Transfer)
        return;
    if (m_reported != m_transfer->transferredBytes() || m_total != m_transfer->totalBytes()) {
        m_reported = m_transfer->transferredBytes();
        m_total = m_transfer->totalBytes();
        emit progress(m_reported, m_total);
        if (m_id != id || m_phase != Phase::Transfer)
            return;
    }
    // Inline replies can queue a final rejection that still needs to be sent.
    if (m_pump.isActive())
        return;
    if (m_transfer->state() == State::Completed)
        finish();
    else if (m_transfer->state() == State::Failed)
        finish(m_transfer->errorString());
    else if (m_transfer->state() == State::Cancelled)
        finish(QStringLiteral("Peer cancelled file transfer"));
    else if (frame)
        m_pump.start();
}
