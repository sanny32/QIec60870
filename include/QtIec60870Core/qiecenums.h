// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QMetaEnum>
#include <QtCore/QString>

// Byte-sized enums remain assignable to the raw wire fields, including private codes.
namespace QIec {
Q_NAMESPACE

enum QIecTypeId : quint8 {
    M_SP_NA_1 = 1, M_SP_TA_1 = 2, M_DP_NA_1 = 3, M_DP_TA_1 = 4, M_ST_NA_1 = 5, M_ST_TA_1 = 6,
    M_BO_NA_1 = 7, M_BO_TA_1 = 8, M_ME_NA_1 = 9, M_ME_TA_1 = 10, M_ME_NB_1 = 11, M_ME_TB_1 = 12,
    M_ME_NC_1 = 13, M_ME_TC_1 = 14, M_IT_NA_1 = 15, M_IT_TA_1 = 16, M_EP_TA_1 = 17,
    M_EP_TB_1 = 18, M_EP_TC_1 = 19, M_PS_NA_1 = 20, M_ME_ND_1 = 21, M_SP_TB_1 = 30,
    M_DP_TB_1 = 31, M_ST_TB_1 = 32, M_BO_TB_1 = 33, M_ME_TD_1 = 34, M_ME_TE_1 = 35,
    M_ME_TF_1 = 36, M_IT_TB_1 = 37, M_EP_TD_1 = 38, M_EP_TE_1 = 39, M_EP_TF_1 = 40,
    C_SC_NA_1 = 45, C_DC_NA_1 = 46, C_RC_NA_1 = 47, C_SE_NA_1 = 48, C_SE_NB_1 = 49,
    C_SE_NC_1 = 50, C_BO_NA_1 = 51, C_SC_TA_1 = 58, C_DC_TA_1 = 59, C_RC_TA_1 = 60,
    C_SE_TA_1 = 61, C_SE_TB_1 = 62, C_SE_TC_1 = 63, C_BO_TA_1 = 64, M_EI_NA_1 = 70,
    C_IC_NA_1 = 100, C_CI_NA_1 = 101, C_RD_NA_1 = 102, C_CS_NA_1 = 103, C_TS_NA_1 = 104,
    C_RP_NA_1 = 105, C_CD_NA_1 = 106, C_TS_TA_1 = 107, P_ME_NA_1 = 110, P_ME_NB_1 = 111,
    P_ME_NC_1 = 112, P_AC_NA_1 = 113, F_FR_NA_1 = 120, F_SR_NA_1 = 121, F_SC_NA_1 = 122,
    F_LS_NA_1 = 123, F_AF_NA_1 = 124, F_SG_NA_1 = 125, F_DR_TA_1 = 126, F_SC_NB_1 = 127
};
Q_ENUM_NS(QIecTypeId)

enum QIecCause : quint8 {
    Periodic = 1, BackgroundScan = 2, Spontaneous = 3, Initialized = 4, Request = 5,
    Activation = 6, ActivationConfirmation = 7, Deactivation = 8, DeactivationConfirmation = 9,
    ActivationTermination = 10, ReturnRemote = 11, ReturnLocal = 12, FileTransfer = 13,
    InterrogatedByStation = 20, InterrogatedByGroup1 = 21, InterrogatedByGroup2 = 22,
    InterrogatedByGroup3 = 23, InterrogatedByGroup4 = 24, InterrogatedByGroup5 = 25,
    InterrogatedByGroup6 = 26, InterrogatedByGroup7 = 27, InterrogatedByGroup8 = 28,
    InterrogatedByGroup9 = 29, InterrogatedByGroup10 = 30, InterrogatedByGroup11 = 31,
    InterrogatedByGroup12 = 32, InterrogatedByGroup13 = 33, InterrogatedByGroup14 = 34,
    InterrogatedByGroup15 = 35, InterrogatedByGroup16 = 36, CounterGeneral = 37,
    CounterGroup1 = 38, CounterGroup2 = 39, CounterGroup3 = 40, CounterGroup4 = 41,
    UnknownTypeId = 44, UnknownCause = 45, UnknownCommonAddress = 46,
    UnknownInformationObjectAddress = 47
};
Q_ENUM_NS(QIecCause)

enum QIecQualifierOfInterrogation : quint8 {
    Station = 20, Group1 = 21, Group2 = 22, Group3 = 23, Group4 = 24, Group5 = 25, Group6 = 26,
    Group7 = 27, Group8 = 28, Group9 = 29, Group10 = 30, Group11 = 31, Group12 = 32,
    Group13 = 33, Group14 = 34, Group15 = 35, Group16 = 36
};
Q_ENUM_NS(QIecQualifierOfInterrogation)

enum QIecQualifierOfCommand : quint8 {
    DefaultPulse = 0, ShortPulse = 1, LongPulse = 2, Persistent = 3
};
Q_ENUM_NS(QIecQualifierOfCommand)

enum QIecQualifierOfParameter : quint8 {
    UnusedParameter = 0, Threshold = 1, SmoothingFactor = 2, LowLimit = 3, HighLimit = 4,
    LocalChange = 64, NotInOperation = 128
};
Q_ENUM_NS(QIecQualifierOfParameter)

enum QIecFileQualifier : quint8 {
    DefaultFileCall = 0, SelectFile = 1, RequestFile = 2, DeactivateFile = 3, DeleteStoredFile = 4,
    SelectSection = 5, RequestSection = 6, DeactivateSection = 7
};
Q_ENUM_NS(QIecFileQualifier)

enum QIecLastQualifier : quint8 {
    EndOfFile = 1, AbortFile = 2, EndOfSection = 3, AbortSection = 4
};
Q_ENUM_NS(QIecLastQualifier)

enum QIecAckQualifier : quint8 {
    FileAccepted = 1, FileRejected = 2, SectionAccepted = 3, SectionRejected = 4
};
Q_ENUM_NS(QIecAckQualifier)

template<class Enum>
QString toString(Enum value)
{
    const auto meta = QMetaEnum::fromType<Enum>();
    if (const char *name = meta.valueToKey(int(value)))
        return QString::fromLatin1(name);
    return QStringLiteral("Unknown(%1)").arg(int(value));
}
} // namespace QIec

using QIec::QIecTypeId;
using QIec::QIecCause;
using QIec::QIecQualifierOfInterrogation;
using QIec::QIecQualifierOfCommand;
using QIec::QIecQualifierOfParameter;
using QIec::QIecFileQualifier;
using QIec::QIecLastQualifier;
using QIec::QIecAckQualifier;
