#include <QtIec60870Core/qiecservices.h>

QIecAsdu QIecServices::generalInterrogation(quint16 commonAddress, quint8 originatorAddress)
{
    constexpr quint8 interrogationCommand = 100; // C_IC_NA_1
    constexpr quint8 activation = 6;

    QIecAsdu asdu;
    asdu.typeId = interrogationCommand;
    asdu.cause = {activation, originatorAddress};
    asdu.commonAddress = commonAddress;
    asdu.objects.append(QIecInformationObject{0, QIecInterrogationCommand{}, {}});
    return asdu;
}
