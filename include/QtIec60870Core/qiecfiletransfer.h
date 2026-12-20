// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"
#include <QtCore/QString>
#include <QtCore/QIODevice>
#include <QtCore/QPointer>
#include <optional>

// One file per transfer. Drain takeOutgoing() after starting and after receive().
// QIecFileSession provides endpoint integration, timeouts and progress signals.
class QIecFileTransfer
{
public:
    struct Address {
        quint16 commonAddress;
        quint32 objectAddress;
        quint16 file;
        quint8 originatorAddress = 0;
    };

    enum class State { Idle, Active, Completed, Cancelled, Failed };

    explicit QIecFileTransfer(Address address, QIecApplicationParameters parameters = {});

    // Start the requesting side, or prepare the serving side to accept a selection.
    bool request(quint32 maxBytes = 0xffffff);
    bool serve(const QByteArray &data, quint32 sectionSize = 65536);

    bool requestArchive(QIecCP56Time2a start, QIecCP56Time2a end, quint32 maxBytes = 0xffffff);
    // Sender-initiated transfer. The receiver calls accept() before feeding FileReady.
    bool offer(const QByteArray &data, quint32 sectionSize = 65536);
    bool accept(quint32 maxBytes = 0xffffff);

    // Caller owns the open binary device. Reads and writes must make synchronous progress.
    // Configure the destination before request(), requestArchive() or accept(). Each
    // verified section is written once. Use QSaveFile and commit only on success
    // if failure or cancellation must leave the previous file intact.
    bool setDestination(QIODevice &device);
    bool serve(QIODevice &source, quint32 length, quint32 sectionSize = 65536);
    bool offer(QIODevice &source, quint32 length, quint32 sectionSize = 65536);
    quint32 totalBytes() const { return _length; }
    quint32 transferredBytes() const { return _progress; }

    // False means the ASDU was not consumed. A consumed negative reply may fail the session.
    bool receive(const QIecAsdu &asdu);
    std::optional<QIecAsdu> takeOutgoing();
    void cancel();

    Address address() const { return _address; }
    State state() const { return _state; }
    QString errorString() const { return _error; }
    // Only the requester can obtain the file, after the final checksum passes.
    std::optional<QByteArray> receivedFile() const;

private:
    enum class Phase { Select, FileReady, FileCall, SectionReady, SectionCall,
                       Sending, Receiving, SectionAck, FileEnd, FileAck };

    bool begin();
    bool beginSending(qint64 length, quint32 sectionSize);
    void announce();
    bool readSection();
    bool writeSection();
    void ioFailure(const QString &message);
    void fail(const QString &message);
    void queue(quint8 type, const QIecInformationObject::Payload &payload);
    void offerSection();
    bool handleCall(const QIecFileCall &call);
    bool handleAck(const QIecFileAck &ack);
    bool handleEnd(const QIecLastSection &end);

    Address _address;
    QIecApplicationParameters _parameters;
    State _state = State::Idle;
    Phase _phase = Phase::Select;
    bool _serving = false;
    QString _error;
    std::optional<QIecAsdu> _pending;
    QByteArray _data;
    QPointer<QIODevice> _device;
    bool _useDevice = false;
    QByteArray _sectionBuffer;
    quint32 _progress = 0;
    quint32 _limit = 0;
    quint32 _length = 0;
    quint32 _sectionSize = 0;
    quint32 _sectionLength = 0;
    quint32 _offset = 0; // Start of the current section.
    quint32 _position = 0; // Bytes transferred within the current section.
    quint8 _section = 0;
    quint8 _sectionSum = 0;
    quint8 _fileSum = 0;
    int _retries = 0;
};
