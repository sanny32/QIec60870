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
    quint32 totalBytes() const { return m_length; }
    quint32 transferredBytes() const { return m_progress; }

    // False means the ASDU was not consumed. A consumed negative reply may fail the session.
    bool receive(const QIecAsdu &asdu);
    std::optional<QIecAsdu> takeOutgoing();
    void cancel();

    Address address() const { return m_address; }
    State state() const { return m_state; }
    QString errorString() const { return m_error; }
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

    Address m_address;
    QIecApplicationParameters m_parameters;
    State m_state = State::Idle;
    Phase m_phase = Phase::Select;
    bool m_serving = false;
    QString m_error;
    std::optional<QIecAsdu> m_pending;
    QByteArray m_data;
    QPointer<QIODevice> m_device;
    bool m_useDevice = false;
    QByteArray m_sectionBuffer;
    quint32 m_progress = 0;
    quint32 m_limit = 0;
    quint32 m_length = 0;
    quint32 m_sectionSize = 0;
    quint32 m_sectionLength = 0;
    quint32 m_offset = 0; // Start of the current section.
    quint32 m_position = 0; // Bytes transferred within the current section.
    quint8 m_section = 0;
    quint8 m_sectionSum = 0;
    quint8 m_fileSum = 0;
    int m_retries = 0;
};
