# QIec60870 API guide

## Build and run

The CMake package exports `QIec60870::QtIec60870Core`, `QIec60870::QtIec101`
and `QIec60870::QtIec104`. Each transport links the core. Request just the
components you use, or omit `COMPONENTS` to load all installed modules.
Link through these targets to inherit C++17, Qt dependencies and TLS definitions.

| CMake option | Default | Effect |
| --- | --- | --- |
| QIEC60870_BUILD_101 | ON | Build the Qt SerialPort transport |
| QIEC60870_BUILD_104 | ON | Build the Qt Network transport |
| QIEC60870_WITH_TLS | ON when available | Compile TLS support with SSL-enabled Qt 6.4 or newer |
| QIEC60870_BUILD_EXAMPLES | OFF | Build the four command-line programs for enabled modules |
| QIEC60870_INSTALL | ON for standalone builds | Install static libraries, headers, license and CMake package |

Run the following pairs in separate terminals from the examples binary directory.
The serial pair requires two connected ports. Substitute the corresponding device names.

| Station | Requester |
| --- | --- |
| `iec104_server 2404` | `iec104_client 127.0.0.1 2404` |
| `iec101_slave /dev/ttyUSB1` | `iec101_master /dev/ttyUSB0` |

Both pairs interrogate station 42. The requester prints IOA 100 (true) and 101
(false) and exits. The TCP example listens on loopback using plain TCP.
[station.h](../examples/station.h) contains the shared application code.

## Application layer

Use a running Qt event loop and keep endpoints and their applications on the
same thread. Connect handlers before opening a port or starting a request.
Use the endpoint as the QObject parent for per-connection applications.

* `QIecAsdu` contains a type ID, cause, station common address, sequence flag and
  information objects. Each object has an address, typed payload and optional
  time tag. A sequence requires consecutive addresses.
* `QIecAsduCodec::encode` and `decode` work on one complete ASDU without transport
  framing. Check the returned optional and pass a QString pointer for details.
  Use `QIecAsduValidator` for profile checks. Match the configured cause,
  common address and object address widths at both ends. IEC 104 uses 2, 2 and
  3 bytes respectively with a 249-byte ASDU limit.
* `QIecEndpoint::trySendAsdu` reports local acceptance. Use `asduReceived`,
  `errorOccurred` and `closed` for subsequent events. A command needs an
  application-level confirmation even after its frame is acknowledged.
* `QIecMasterApplication` provides requests such as `interrogate` and `read`.
  Check the returned handle. Its transaction manager emits `confirmed`,
  `dataReceived` and `finished`. Check the final state for completion.
  The manager rejects overlapping requests with indistinguishable replies.
  Its timeout covers the entire transaction, including selection and execution.
  Local cancellation cannot undo a command already sent.
* `QIecSlaveApplication` routes requests by station. Answer each request using
  the supplied ID. Use `respondToInterrogation` for batches and `respondToRead`
  for a single point. Configure direct or select-before-operate control through
  `commands()`. Validate the operation before confirming and report its outcome
  with `complete`.
* `QIecFileSession` handles one operation per endpoint and station. Use
  `request`, `requestArchive`, `requestDirectory`, `requestDelete` or `offer`.
  Authorize incoming requests locally and keep any supplied QIODevice alive
  until `finished`. Set a receive size limit. Publish a temporary destination
  only after `finished(true)`. The application chooses paths and performs
  authorized deletions.

## IEC 101

Set `QIec101Parameters::portName` and open a `QIec101Master` or `QIec101Slave`.
Defaults are 9600 baud, 8E1, unbalanced mode and link address 1. Link addresses
are independent of ASDU common addresses. Configure `masterAddress` for balanced
operation. Serial timers are in milliseconds. Use the port's `validator()` for
its application profile.

Use `addStation` for additional endpoints on a multidrop master. Watch
`isLinkReady` and `linkError` per address. The slave can enqueue data with
`sendClass`. Queue capacity applies per station and class. For an existing
bidirectional device use `openDevice` and keep the device alive while open.

## IEC 104

Call `QIec104Client::connectToHost` or `QIec104Server::listen`. Install handlers
on each server-owned session in `sessionOpened`. Use a QPointer if retaining a
session after it closes. The client sends STARTDT automatically unless
`autoStart` is false. Wait for `dataTransferChanged(true)` before interrogation.

The default transmit window k is 12 and the receive acknowledgement threshold
w is 8. The waiting queue holds 1024 additional ASDUs. Resume production on
`queueSpaceAvailable` after backpressure. Timers use std::chrono::seconds.
The defaults are 30 for connection establishment (t0), 15 for confirmation
(t1), 10 for delayed acknowledgement (t2) and 20 for idle testing (t3).

Configure server redundancy groups before listening. Enqueue shared events on
`QIec104RedundancyGroup` and send direct replies on the requesting session.
`QIec104RedundantClient` keeps standby links open. Losing the active link
ends pending transactions. Commands are never replayed automatically.

### TLS

The imported target defines `QIEC104_HAS_TLS` when available. Leaving
`parameters.tls` empty selects plain TCP. Providing a configuration requires
TLS and never retries over plain TCP. The client verifies the chain and the
host name. Use `tlsPeerName` for a DNS identity when connecting by IP.
The following snippets assume a trusted CA list, a server certificate chain
and a private key loaded by the application.

```cpp
QIec104ConnectionParameters clientParams;
clientParams.tls = QSslConfiguration::defaultConfiguration();
clientParams.tls->setCaCertificates(roots);
clientParams.tlsPeerName = QStringLiteral("station.example.org");
client.connectToHost(QStringLiteral("192.0.2.1"), 19998, clientParams);
```

```cpp
QIec104ConnectionParameters serverParams;
serverParams.tls = QSslConfiguration::defaultConfiguration();
serverParams.tls->setLocalCertificateChain(serverChain);
serverParams.tls->setPrivateKey(serverKey);
serverParams.tls->setPeerVerifyMode(QSslSocket::VerifyNone);
server.listen(QHostAddress::Any, 19998, serverParams);
```

This server configuration accepts clients without certificates. For mutual TLS
set the server mode to `QSslSocket::VerifyPeer`, supply its trusted client CAs
with `setCaCertificates`, and set the client's local chain and private key before
connecting. Check `isEncrypted()` and `peerCertificate()` on the connection.
The application controls access to stations and commands.

TLS uses Qt Network's runtime backend and requires TLS 1.2 or newer. The
`iec104tls` test is registered when the OpenSSL command-line tool is available.
It issues temporary certificates and selects Qt's OpenSSL backend when present.

## Diagnostics and tests

`statistics()` on a serial port, TCP client or server session counts protocol
frames and bytes, errors and serial retries. Counters survive reconnects until
`resetStatistics()`. Sent frames count local queue or socket acceptance.
Received frames include valid bus traffic before address filtering. TLS record
overhead is excluded. **The frameSent and frameReceived signals expose plaintext
even over TLS.** Limit access to trace handlers.

Enable `QT_LOGGING_RULES="qiec60870.transport.*=true"` for lifecycle events,
errors and frame sizes. Run `ctest --test-dir build -L stress --output-on-failure`
for deterministic codec and concurrent TCP tests.
