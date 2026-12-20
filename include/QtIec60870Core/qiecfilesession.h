// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecendpoint.h"
#include "qiecfiletransfer.h"
#include <QtCore/QTimer>

// One active operation per station and endpoint. Both peers can initiate a transfer.
// Use in the endpoint's thread with an active Qt event loop.
class QIecFileSession : public QObject
{
    Q_OBJECT
public:
    using Address = QIecFileTransfer::Address;
    explicit QIecFileSession(QIecEndpoint &endpoint, quint16 station,
                             QIecApplicationParameters parameters = {}, QObject *parent = nullptr);

    bool request(Address address, QIODevice *destination = nullptr, quint32 limit = 0xffffff);
    bool requestArchive(Address address, QIecCP56Time2a start, QIecCP56Time2a end,
                        QIODevice *destination = nullptr, quint32 limit = 0xffffff);
    bool requestDirectory(Address address, int maxEntries = 65535);
    bool requestDelete(Address address);
    bool offer(Address address, const QByteArray &data, quint32 sectionSize = 65536);
    bool offer(Address address, QIODevice &source, quint32 length, quint32 sectionSize = 65536);

    // Answer incomingRequest using its id. No paths are derived from network data.
    bool provideFile(quint64 id, const QByteArray &data, quint32 sectionSize = 65536);
    bool provideFile(quint64 id, QIODevice &source, quint32 length, quint32 sectionSize = 65536);
    bool acceptOffer(quint64 id, QIODevice *destination = nullptr, quint32 limit = 0xffffff);
    bool provideDirectory(quint64 id, QList<QIecInformationObject> entries);
    // The application authorizes and performs the deletion before confirming it.
    bool confirmDelete(quint64 id, bool deleted);
    bool reject(quint64 id);

    bool setTimeout(int inactivityMs);
    void cancel();
    bool isBusy() const { return _phase != Phase::Idle; }
    QString errorString() const { return _error; }
    std::optional<QByteArray> receivedFile() const;
    QList<QIecInformationObject> directory() const { return _directory; }

signals:
    void incomingRequest(quint64 id, QIecAsdu request);
    // High-water mark. Only finished(true) confirms the final checksum and ACK.
    void progress(quint32 bytes, quint32 total);
    void finished(bool success);

private:
    enum class Phase { Idle, Incoming, Transfer, Directory, Delete, Listing };
    bool available(Address address) const;
    bool valid(const QIecAsdu &a) const;
    void start(Phase phase, Address address);
    bool startTransfer(QIecFileTransfer transfer);
    bool startCall(Address address, QIecFileQualifier qualifier);
    bool awaiting(quint64 id) const;
    bool fileRequested(quint64 id) const;
    void receive(const QIecAsdu &a);
    void receiveDirectory(const QIecAsdu &a);
    void pump();
    void finish(const QString &error = {});
    void abort(const QString &error);
    void send(const QIecAsdu &a);
    void closed();

    QPointer<QIecEndpoint> _endpoint;
    quint16 _station;
    QIecApplicationParameters _parameters;
    Address _address{};
    Phase _phase = Phase::Idle;
    quint64 _id = 0;
    QIecAsdu _request;
    std::optional<QIecFileTransfer> _transfer;
    QList<QIecAsdu> _listing;
    QList<QIecInformationObject> _directory;
    int _limit = 0;
    quint32 _reported = 0;
    quint32 _total = 0;
    QTimer _timeout;
    QTimer _pump;
    QString _error;
};
