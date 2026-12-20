#pragma once

#include "qiecapplicationparameters.h"
#include "qiecasdu.h"
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <optional>

class QIecAsduCodec
{
public:
    virtual ~QIecAsduCodec() = default;

    virtual std::optional<QByteArray> encode(const QIecAsdu &asdu,
                                             const QIecApplicationParameters &parameters,
                                             QString *error = nullptr) const = 0;
    virtual std::optional<QIecAsdu> decode(QByteArrayView data,
                                          const QIecApplicationParameters &parameters,
                                          QString *error = nullptr) const = 0;
};
