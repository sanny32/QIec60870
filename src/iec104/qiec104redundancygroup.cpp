// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec104/qiec104redundancygroup.h>
#include <QtIec60870Core/qiecasducodec.h>
#include <QtIec60870Core/qiecasduvalidator.h>
#include <QtCore/QScopedValueRollback>
#include "qiec104apci_p.h"

using Session = QIec104ServerSession;

QIec104RedundancyGroup::QIec104RedundancyGroup(const QString &name, int capacity, QObject *parent)
    : QObject(parent), _name(name), _capacity(capacity)
{
}

Session *QIec104RedundancyGroup::activeSession() const
{
    return _owner && _owner->isDataTransferActive() ? _owner.data() : nullptr;
}

bool QIec104RedundancyGroup::enqueue(const QIecAsdu &event)
{
    using C = QIecCause;
    const auto cause = event.cause.code;
    if (_events.size() >= _capacity || event.typeId > QIecTypeId::M_EP_TF_1
        || (cause != C::Spontaneous && cause != C::Periodic && cause != C::BackgroundScan
            && cause != C::ReturnRemote && cause != C::ReturnLocal))
        return false;
    QIecAsduValidator validator;
    validator.profile = QIecAsduValidator::Profile::Iec104;
    validator.direction = QIecAsduValidator::Direction::Monitor;
    if (!validator.validate(event))
        return false;
    _events.enqueue(*QIecAsduCodec{}.encode(event, validator.parameters));
    pump();
    return true;
}

void QIec104RedundancyGroup::attach(Session *session)
{
    session->_group = this;
    connect(session, &Session::dataTransferChanged, this, [this, session](bool active) {
        if (!active) {
            if (_owner == session)
                emit activeSessionChanged(nullptr);
            return;
        }
        auto previous = _owner;
        if (previous != session) {
            _owner = session;
            _inFlight = 0;
            // A new STARTDT supersedes the active connection. A clean STOPDT
            // leaves the previous connection available as a standby.
            if (previous && (previous->isDataTransferActive() || previous->apci()->outstanding()))
                previous->close();
        }
        if (activeSession() == session) {
            emit activeSessionChanged(session);
            pump();
        }
    });
    connect(session, &Session::closed, this, [this, session] {
        if (_owner == session) {
            _owner.clear();
            _inFlight = 0;
        }
    });
    connect(session->apci(), &QIec104Apci::groupAcknowledged, this, [this, session](int count) {
        if (_owner != session)
            return;
        const bool full = _events.size() == _capacity;
        _events.remove(0, count);
        _inFlight -= count;
        if (full)
            emit queueSpaceAvailable();
    });
    connect(session->apci(), &QIec104Apci::windowAvailable, this, &QIec104RedundancyGroup::pump);
}

void QIec104RedundancyGroup::pump()
{
    if (_pumping)
        return;
    QScopedValueRollback<bool> guard(_pumping, true);
    while (_inFlight < _events.size()) {
        auto *session = activeSession();
        if (!session)
            return;
        const auto bytes = _events.at(_inFlight);
        ++_inFlight;
        if (!session->apci()->sendGroupEvent(bytes)) {
            --_inFlight;
            return;
        }
    }
}
