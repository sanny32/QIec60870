// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104connectionparameters.h"
#include <QtIec60870Core/qiectransportendpoint.h>
#include <QtNetwork/QHostAddress>

class QIec104Apci;
class QTcpSocket;

// Shared transport for a client or one accepted server connection.
class QIec104Connection : public QIecTransportEndpoint
{
    Q_OBJECT
public:
    bool isConnected() const;
    bool isEncrypted() const;
#ifdef QIEC104_HAS_TLS
    QSslCertificate peerCertificate() const;
#endif
    bool isDataTransferActive() const;
    virtual QHostAddress peerAddress() const;
    virtual quint16 peerPort() const;
    bool testConnection();

    // Accepted ASDUs wait in the bounded APCI queue while transfer is stopped.
    bool trySendAsdu(const QIecAsdu &asdu) override;
    void sendAsdu(const QIecAsdu &asdu) override;
    void close() override;

signals:
    void dataTransferChanged(bool active);
    void queueSpaceAvailable();

protected:
    explicit QIec104Connection(QObject *parent = nullptr);
    void attach(QTcpSocket *socket, const QIec104ConnectionParameters &parameters, bool client);
    QIec104Apci *apci() const { return _apci; }

private:
    void readAvailable();
    void finish(const QString &error = {});
    QTcpSocket *_socket = nullptr;
    QIec104Apci *_apci = nullptr;
    bool _closing = false;
};
