// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include "tcp_test_p.h"
#include <QtIec104/qiec104client.h>
#include <QtIec104/qiec104server.h>
#include <QtIec60870Core/qiecservices.h>
#include <QtCore/QFile>
#include <QtCore/QProcess>
#include <QtCore/QTemporaryDir>
#include <QtNetwork/QSslKey>
#include <QtNetwork/QSslSocket>

namespace {
using Params = QIec104ConnectionParameters;

void checkPair(const Params &serverParams, const Params &clientParams, bool success)
{
    QIec104Server server;
    QIec104Client client;
    bool closed = false, delivered = false;
    int sessions = 0;
    bool connected = false;
    QObject::connect(&client, &QIec104Client::connected, [&] { connected = true; });
    QObject::connect(&client, &QIecEndpoint::closed, [&] { closed = true; });
    QObject::connect(&server, &QIec104Server::sessionOpened, [&](QIec104ServerSession *session) {
        ++sessions;
        CHECK(session->isEncrypted());
        QObject::connect(session, &QIec104Connection::dataTransferChanged, [success](bool active) {
            CHECK(success || !active);
        });
        if (serverParams.tls->peerVerifyMode() == QSslSocket::VerifyPeer)
            CHECK(!session->peerCertificate().isNull());
        QObject::connect(session, &QIecEndpoint::asduReceived, [&](const QIecAsdu &a) {
            CHECK(a.typeId == QIecTypeId::C_IC_NA_1 && a.commonAddress == 42);
            delivered = true;
        });
    });
    server.listen(QHostAddress::LocalHost, 0, serverParams);
    CHECK(server.isListening());
    client.connectToHost(QStringLiteral("127.0.0.1"), server.serverPort(), clientParams);
    if (success) {
        WAIT(client.isDataTransferActive() || closed);
        CHECK(!closed && client.isEncrypted() && !client.peerCertificate().isNull());
        CHECK(client.trySendAsdu(QIecServices::generalInterrogation(42)));
        WAIT(delivered);
        CHECK(sessions == 1);
    } else {
        WAIT(closed);
        // The server can finish its handshake before the client rejects its name.
        WAIT(!server.sessionCount());
        CHECK(!delivered && !client.isConnected());
        if (serverParams.tls->peerVerifyMode() == QSslSocket::VerifyPeer)
            CHECK(!sessions);
        else
            CHECK(!connected);
    }
    client.close();
    server.close();
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    CHECK(argc == 2);
    if (QSslSocket::availableBackends().contains("openssl"))
        QSslSocket::setActiveBackend("openssl");
    CHECK(QSslSocket::supportsSsl());
    QTemporaryDir dir;
    CHECK(dir.isValid());
    auto run = [&](const QStringList &args) {
        QProcess process;
        process.setWorkingDirectory(dir.path());
        process.start(app.arguments().at(1), args);
        CHECK(process.waitForFinished() && process.exitCode() == 0);
    };
    QFile configFile(dir.filePath("req.cnf"));
    CHECK(configFile.open(QIODevice::WriteOnly));
    configFile.write("[req]\ndistinguished_name=dn\n[dn]\n[ca_ext]\nbasicConstraints=critical,CA:TRUE\n");
    configFile.close();
    run({"req", "-new", "-x509", "-nodes", "-newkey", "rsa:2048", "-keyout", "ca.key",
         "-out", "ca.pem", "-days", "1", "-subj", "/CN=Test CA",
         "-config", "req.cnf", "-extensions", "ca_ext"});
    const auto roots = QSslCertificate::fromPath(dir.filePath("ca.pem"));
    CHECK(roots.size() == 1);
    auto identity = [&](const QString &name, const QByteArray &usage) {
        run({"req", "-config", "req.cnf", "-new", "-nodes", "-newkey", "rsa:2048", "-keyout", name + ".key",
             "-out", name + ".csr", "-subj", "/CN=" + name});
        QFile ext(dir.filePath("ext"));
        CHECK(ext.open(QIODevice::WriteOnly | QIODevice::Truncate));
        ext.write("basicConstraints=CA:FALSE\nsubjectAltName=DNS:" + name.toLatin1()
                  + "\nextendedKeyUsage=" + usage + "\n");
        ext.close();
        run({"x509", "-req", "-in", name + ".csr", "-CA", "ca.pem", "-CAkey", "ca.key",
             "-CAcreateserial", "-out", name + ".pem", "-days", "1", "-extfile", "ext"});
        QFile key(dir.filePath(name + ".key"));
        CHECK(key.open(QIODevice::ReadOnly));
        auto config = QSslConfiguration::defaultConfiguration();
        config.setCaCertificates(roots);
        config.setLocalCertificateChain(QSslCertificate::fromPath(dir.filePath(name + ".pem")));
        config.setPrivateKey(QSslKey(&key, QSsl::Rsa));
        return config;
    };
    Params server, client;
    server.tls = identity("localhost", "serverAuth");
    server.tls->setPeerVerifyMode(QSslSocket::VerifyNone);
    client.tlsPeerName = "localhost";
    client.tls = QSslConfiguration::defaultConfiguration();
    client.tls->setCaCertificates(roots);
    checkPair(server, client, true);
    auto bad = client;
    bad.tlsPeerName = "mismatch.invalid";
    checkPair(server, bad, false);
    bad = client;
    bad.tls->setCaCertificates({});
    bad.tls->setPeerVerifyMode(QSslSocket::VerifyNone);
    checkPair(server, bad, false);
    server.tls->setPeerVerifyMode(QSslSocket::VerifyPeer);
    checkPair(server, client, false);
    client.tls = identity("client", "clientAuth");
    checkPair(server, client, true);
}
