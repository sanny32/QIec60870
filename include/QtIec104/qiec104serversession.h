// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiec104connection.h"

// Created and owned by QIec104Server. Use QPointer when retaining a session.
class QIec104ServerSession : public QIec104Connection
{
    Q_OBJECT

private:
    friend class QIec104Server;
    QIec104ServerSession(QTcpSocket *socket, const QIec104ConnectionParameters &parameters,
                         QObject *parent);
};
