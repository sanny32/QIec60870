// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"
#include <QtCore/QString>
#include <optional>

// One requested file per session. Drain takeOutgoing() after request() and
// receive(). The transport owns scheduling, timeouts and delivery of each ASDU.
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

    // False means the ASDU was not consumed. A consumed negative reply may fail the session.
    bool receive(const QIecAsdu &asdu);
    std::optional<QIecAsdu> takeOutgoing();
    void cancel();

    State state() const { return m_state; }
    QString errorString() const { return m_error; }
    // Only the requester can obtain the file, after the final checksum passes.
    std::optional<QByteArray> receivedFile() const;

private:
    enum class Phase { Select, FileReady, FileCall, SectionReady, SectionCall,
                       Sending, Receiving, SectionAck, FileEnd, FileAck };

    bool begin();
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
