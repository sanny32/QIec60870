// SPDX-FileCopyrightText: 2026 QIec60870 contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIec60870Core/qiecenums.h>

namespace QIecPrivate {
enum class Kind {
    Single, Double, Normalized, Scaled, Floating, NormalizedWithoutQuality,
    IntegratedTotal, EndOfInitialization, SingleCommand, DoubleCommand, Interrogation,
    CounterInterrogation, Read, ClockSynchronization, Test, ResetProcess, DelayAcquisition, TimedTest,
    Step, BitString, ProtectionEvent, ProtectionStart, ProtectionOutput, PackedPoints,
    Regulating, NormalizedSetpoint, ScaledSetpoint, FloatSetpoint, BitStringCommand,
    NormalizedParameter, ScaledParameter, FloatParameter, ParameterActivation,
    FileReady, SectionReady, FileCall, LastSection, FileAck, FileSegment, Directory, QueryLog
};

struct Format
{
    QIecTypeId type;
    Kind kind;
    int payloadSize;
    int timeSize;

    bool requiresSequence() const { return kind == Kind::Directory; }
    bool allowsSequence() const { return requiresSequence() || (!singleObjectOnly() && !timeSize); }

    bool requiresZeroAddress() const
    {
        return kind == Kind::EndOfInitialization || (type >= 100 && type <= 107 && kind != Kind::Read);
    }

    bool singleObjectOnly() const
    {
        return (type >= 45 && kind != Kind::Directory)
            || kind == Kind::ProtectionStart || kind == Kind::ProtectionOutput;
    }
};

inline const Format *formatFor(quint8 type)
{
    static constexpr Format formats[] = {
        {QIecTypeId::M_SP_NA_1, Kind::Single, 1, 0},
        {QIecTypeId::M_SP_TA_1, Kind::Single, 1, 3},
        {QIecTypeId::M_DP_NA_1, Kind::Double, 1, 0},
        {QIecTypeId::M_DP_TA_1, Kind::Double, 1, 3},
        {QIecTypeId::M_ST_NA_1, Kind::Step, 2, 0},
        {QIecTypeId::M_ST_TA_1, Kind::Step, 2, 3},
        {QIecTypeId::M_BO_NA_1, Kind::BitString, 5, 0},
        {QIecTypeId::M_BO_TA_1, Kind::BitString, 5, 3},
        {QIecTypeId::M_ME_NA_1, Kind::Normalized, 3, 0},
        {QIecTypeId::M_ME_TA_1, Kind::Normalized, 3, 3},
        {QIecTypeId::M_ME_NB_1, Kind::Scaled, 3, 0},
        {QIecTypeId::M_ME_TB_1, Kind::Scaled, 3, 3},
        {QIecTypeId::M_ME_NC_1, Kind::Floating, 5, 0},
        {QIecTypeId::M_ME_TC_1, Kind::Floating, 5, 3},
        {QIecTypeId::M_IT_NA_1, Kind::IntegratedTotal, 5, 0},
        {QIecTypeId::M_IT_TA_1, Kind::IntegratedTotal, 5, 3},
        {QIecTypeId::M_EP_TA_1, Kind::ProtectionEvent, 3, 3},
        {QIecTypeId::M_EP_TB_1, Kind::ProtectionStart, 4, 3},
        {QIecTypeId::M_EP_TC_1, Kind::ProtectionOutput, 4, 3},
        {QIecTypeId::M_PS_NA_1, Kind::PackedPoints, 5, 0},
        {QIecTypeId::M_ME_ND_1, Kind::NormalizedWithoutQuality, 2, 0},
        {QIecTypeId::M_SP_TB_1, Kind::Single, 1, 7},
        {QIecTypeId::M_DP_TB_1, Kind::Double, 1, 7},
        {QIecTypeId::M_ST_TB_1, Kind::Step, 2, 7},
        {QIecTypeId::M_BO_TB_1, Kind::BitString, 5, 7},
        {QIecTypeId::M_ME_TD_1, Kind::Normalized, 3, 7},
        {QIecTypeId::M_ME_TE_1, Kind::Scaled, 3, 7},
        {QIecTypeId::M_ME_TF_1, Kind::Floating, 5, 7},
        {QIecTypeId::M_IT_TB_1, Kind::IntegratedTotal, 5, 7},
        {QIecTypeId::M_EP_TD_1, Kind::ProtectionEvent, 3, 7},
        {QIecTypeId::M_EP_TE_1, Kind::ProtectionStart, 4, 7},
        {QIecTypeId::M_EP_TF_1, Kind::ProtectionOutput, 4, 7},
        {QIecTypeId::C_SC_NA_1, Kind::SingleCommand, 1, 0},
        {QIecTypeId::C_DC_NA_1, Kind::DoubleCommand, 1, 0},
        {QIecTypeId::C_RC_NA_1, Kind::Regulating, 1, 0},
        {QIecTypeId::C_SE_NA_1, Kind::NormalizedSetpoint, 3, 0},
        {QIecTypeId::C_SE_NB_1, Kind::ScaledSetpoint, 3, 0},
        {QIecTypeId::C_SE_NC_1, Kind::FloatSetpoint, 5, 0},
        {QIecTypeId::C_BO_NA_1, Kind::BitStringCommand, 4, 0},
        {QIecTypeId::C_SC_TA_1, Kind::SingleCommand, 1, 7},
        {QIecTypeId::C_DC_TA_1, Kind::DoubleCommand, 1, 7},
        {QIecTypeId::C_RC_TA_1, Kind::Regulating, 1, 7},
        {QIecTypeId::C_SE_TA_1, Kind::NormalizedSetpoint, 3, 7},
        {QIecTypeId::C_SE_TB_1, Kind::ScaledSetpoint, 3, 7},
        {QIecTypeId::C_SE_TC_1, Kind::FloatSetpoint, 5, 7},
        {QIecTypeId::C_BO_TA_1, Kind::BitStringCommand, 4, 7},
        {QIecTypeId::M_EI_NA_1, Kind::EndOfInitialization, 1, 0},
        {QIecTypeId::C_IC_NA_1, Kind::Interrogation, 1, 0},
        {QIecTypeId::C_CI_NA_1, Kind::CounterInterrogation, 1, 0},
        {QIecTypeId::C_RD_NA_1, Kind::Read, 0, 0},
        {QIecTypeId::C_CS_NA_1, Kind::ClockSynchronization, 0, 7},
        {QIecTypeId::C_TS_NA_1, Kind::Test, 2, 0},
        {QIecTypeId::C_RP_NA_1, Kind::ResetProcess, 1, 0},
        {QIecTypeId::C_CD_NA_1, Kind::DelayAcquisition, 2, 0},
        {QIecTypeId::C_TS_TA_1, Kind::TimedTest, 2, 7},
        {QIecTypeId::P_ME_NA_1, Kind::NormalizedParameter, 3, 0},
        {QIecTypeId::P_ME_NB_1, Kind::ScaledParameter, 3, 0},
        {QIecTypeId::P_ME_NC_1, Kind::FloatParameter, 5, 0},
        {QIecTypeId::P_AC_NA_1, Kind::ParameterActivation, 1, 0},
        {QIecTypeId::F_FR_NA_1, Kind::FileReady, 6, 0},
        {QIecTypeId::F_SR_NA_1, Kind::SectionReady, 7, 0},
        {QIecTypeId::F_SC_NA_1, Kind::FileCall, 4, 0},
        {QIecTypeId::F_LS_NA_1, Kind::LastSection, 5, 0},
        {QIecTypeId::F_AF_NA_1, Kind::FileAck, 4, 0},
        {QIecTypeId::F_SG_NA_1, Kind::FileSegment, 4, 0}, // Plus LOS bytes
        {QIecTypeId::F_DR_TA_1, Kind::Directory, 6, 7},
        {QIecTypeId::F_SC_NB_1, Kind::QueryLog, 16, 0}
    };
    for (const auto &format : formats) {
        if (format.type == type)
            return &format;
    }
    return nullptr;
}

} // namespace QIecPrivate
