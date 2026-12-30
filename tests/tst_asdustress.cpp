// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#include <QtIec60870Core/qiecasducodec.h>
#include <QtCore/QRandomGenerator>

int main()
{
    QIecAsduCodec codec;
    QRandomGenerator random(60870);
    for (int i = 0; i < 10000; ++i) {
        QIecApplicationParameters params{quint8(1 + random.bounded(2)), quint8(1 + random.bounded(2)),
                                         quint8(1 + random.bounded(3)), 249};
        QIecAsdu a{QIecTypeId::M_SP_NA_1, {QIecCause::Spontaneous}, 42, bool(i % 2), {}};
        const int size = 1 + random.bounded(a.sequence ? 127 : 60);
        for (int j = 0; j < size; ++j)
            a.objects.append({quint32(1 + j), QIecSinglePoint{bool(random.bounded(2)), {}}, {}});
        const auto bytes = codec.encode(a, params);
        if (!bytes || codec.decode(QByteArrayView(*bytes).first(random.bounded(int(bytes->size()))), params))
            qFatal("Unexpected truncation result at iteration %d", i);
        const auto decoded = codec.decode(*bytes, params);
        if (!decoded || codec.encode(*decoded, params) != bytes)
            qFatal("Round trip failed at iteration %d", i);
    }
}
