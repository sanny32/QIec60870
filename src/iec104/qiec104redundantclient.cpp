// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104redundantclient.h>
#include <QtCore/QTimer>
#include <utility>

QIec104RedundantClient::QIec104RedundantClient(QObject *parent)
    : QIecEndpoint(parent)
{
}

bool QIec104RedundantClient::open(const QList<Destination> &destinations,
                                  QIec104ConnectionParameters parameters, int retryMs)
{
    if (!_links.isEmpty() || destinations.isEmpty() || !parameters.isValid() || retryMs <= 0)
        return false;
    for (const auto &dest : destinations) {
        if (dest.host.trimmed().isEmpty() || !dest.port)
            return false;
    }
    parameters.autoStart = false;
    for (const auto &dest : destinations) {
        auto *link = new QIec104Client(this);
        const int index = int(_links.size());
        _links.append(link);
        const auto dial = [this, link, index, dest, parameters] {
            if (_links.value(index) == link)
                link->connectToHost(dest.host, dest.port, parameters);
        };
        connect(link, &QIec104Client::connected, this, &QIec104RedundantClient::activate);
        connect(link, &QIec104Client::dataTransferChanged, this, [this, index](bool active) {
            if (!active || _candidate != index)
                return;
            _active = index;
            emit opened();
            if (_active == index)
                emit activeChanged(index);
        });
        connect(link, &QIecEndpoint::asduReceived, this, [this, index](const QIecAsdu &a) {
            if (_active == index)
                emit asduReceived(a);
        });
        connect(link, &QIecEndpoint::errorOccurred, this, [this, index](const QString &error) {
            emit linkError(index, error);
            if (_active == index)
                emit errorOccurred(error);
        });
        connect(link, &QIecEndpoint::closed, this, [this, link, index, retryMs, dial] {
            QTimer::singleShot(retryMs, link, dial);
            if (_candidate != index)
                return;
            _candidate = -1;
            if (_active == index) {
                _active = -1;
                emit closed();
                emit activeChanged(-1);
            }
            activate();
        });
        QTimer::singleShot(0, link, dial);
    }
    return true;
}

bool QIec104RedundantClient::isConnected(int index) const
{
    return index >= 0 && index < _links.size() && _links.at(index)->isConnected();
}

void QIec104RedundantClient::activate()
{
    if (_candidate != -1)
        return;
    for (int i = 0; i < _links.size(); ++i) {
        if (isConnected(i)) {
            _candidate = i;
            _links.at(i)->startTransfer();
            return;
        }
    }
}

bool QIec104RedundantClient::trySendAsdu(const QIecAsdu &asdu)
{
    if (!isConnected(_active)) {
        emit errorOccurred(QStringLiteral("No active IEC 104 link"));
        return false;
    }
    return _links.at(_active)->trySendAsdu(asdu);
}

void QIec104RedundantClient::sendAsdu(const QIecAsdu &asdu)
{
    trySendAsdu(asdu);
}

void QIec104RedundantClient::close()
{
    if (_links.isEmpty())
        return;
    const auto links = std::exchange(_links, {});
    const bool active = _active >= 0;
    _candidate = _active = -1;
    for (auto *link : links) {
        link->disconnect(this);
        link->close();
        link->deleteLater();
    }
    if (active) {
        emit closed();
        emit activeChanged(-1);
    }
}
