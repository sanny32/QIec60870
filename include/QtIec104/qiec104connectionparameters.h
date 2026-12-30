// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QtGlobal>
#include <chrono>
#include <limits>
#ifdef QIEC104_HAS_TLS
#include <QtNetwork/QSslConfiguration>
#include <optional>
#endif

struct QIec104ConnectionParameters
{
    quint16 k = 12;
    quint16 w = 8;
    std::chrono::seconds t0{30};
    std::chrono::seconds t1{15};
    std::chrono::seconds t2{10};
    std::chrono::seconds t3{20};
    quint16 maxQueuedAsdus = 1024; // Waiting to send, excluding the k in flight.

    bool autoStart = true; // Client sends STARTDT act on TCP connection.

#ifdef QIEC104_HAS_TLS
    // Empty selects plain TCP. TLS always verifies the server certificate.
    std::optional<QSslConfiguration> tls;
    QString tlsPeerName; // Defaults to the host passed to connectToHost().
#endif

    constexpr bool isValid() const noexcept
    {
        const auto validTimer = [](std::chrono::seconds t) {
            // QTimer takes a signed millisecond interval.
            return t.count() > 0 && t.count() <= (std::numeric_limits<int>::max)() / 1000;
        };
        return k > 0 && k <= 32767 && w > 0 && w <= 32767 && maxQueuedAsdus > 0
            && validTimer(t0) && validTimer(t1) && validTimer(t2) && validTimer(t3) && t2 < t1;
    }
};
