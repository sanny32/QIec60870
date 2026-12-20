// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104connection.h"

class QIec104RedundancyGroup;

// Created and owned by QIec104Server. Use QPointer when retaining a session.
class QIec104ServerSession : public QIec104Connection
{
    Q_OBJECT

public:
    QIec104RedundancyGroup *redundancyGroup() const { return _group; }

private:
    friend class QIec104RedundancyGroup;
    QIec104RedundancyGroup *_group = nullptr;
    friend class QIec104Server;
    QIec104ServerSession(QTcpSocket *socket, const QIec104ConnectionParameters &parameters,
                         QObject *parent);
};
