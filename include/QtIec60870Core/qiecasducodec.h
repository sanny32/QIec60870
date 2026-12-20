// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <optional>

// One complete ASDU without link or APCI framing. Supported type IDs:
// 1–4, 9–16, 21, 30, 31, 34–37, 45, 46, 58, 59, 70 and 100–107.
// SQ requires consecutive addresses in objects. Time tags retain their raw bytes.
// Both operations return nullopt on failure and clear the optional error on success.
class QIecAsduCodec
{
public:
    virtual ~QIecAsduCodec() = default;

    virtual std::optional<QByteArray> encode(const QIecAsdu &asdu,
                                             const QIecApplicationParameters &parameters,
                                             QString *error = nullptr) const;
    virtual std::optional<QIecAsdu> decode(QByteArrayView data,
                                          const QIecApplicationParameters &parameters,
                                          QString *error = nullptr) const;
};
