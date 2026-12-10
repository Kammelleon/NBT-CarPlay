/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the names of the phases and results. */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"
#include "plugins/carplay/util/log_state.h"

static const char* const PHASE_NAME[PH_N] = {
    [PH_START] = "START",
    [PH_ACP] = "ACP",
    [PH_USB_STACK] = "USB_STACK",
    [PH_USB_DEVICE] = "USB_DEVICE",
    [PH_USB_ATTACHED] = "USB_ATTACHED",
    [PH_CARPLAY_CONFIG] = "CARPLAY_CONFIG",
    [PH_USB_PIPES] = "USB_PIPES",
    [PH_NCM] = "NCM",
    [PH_MUX] = "MUX",
    [PH_PAIR_RECORD] = "PAIR_RECORD",
    [PH_TRUST_ASKED] = "TRUST_ASKED",
    [PH_PAIRED] = "PAIRED",
    [PH_LOCKDOWN] = "LOCKDOWN",
    [PH_CARKIT] = "CARKIT",
    [PH_IAP2_LINK] = "IAP2_LINK",
    [PH_IAP2_AUTH] = "IAP2_AUTH",
    [PH_IAP2_IDENT] = "IAP2_IDENT",
    [PH_CARPLAY_START] = "CARPLAY_START",
    [PH_AIRPLAY] = "AIRPLAY",
    [PH_AIRPLAY_VERIFIED] = "AIRPLAY_VERIFIED",
    [PH_AIRPLAY_SETUP] = "AIRPLAY_SETUP",
    [PH_VIDEO] = "VIDEO",
};

static const char* const RESULT_NAME[CP_R_N] = {
    [CP_R_UNKNOWN] = "UNKNOWN",
    [CP_R_USAGE] = "USAGE",
    [CP_R_NO_RANDOM] = "NO_RANDOM",
    [CP_R_ACP_FAIL] = "ACP_FAIL",
    [CP_R_NO_THREAD] = "NO_THREAD",
    [CP_R_USB_STACK] = "USB_STACK",
    [CP_R_NO_DEVICE] = "NO_DEVICE",
    [CP_R_USB_HELD] = "USB_HELD",
    [CP_R_USB_GONE] = "USB_GONE",
    [CP_R_USB_ATTACH] = "USB_ATTACH",
    [CP_R_NO_CARPLAY_CONFIG] = "NO_CARPLAY_CONFIG",
    [CP_R_USB_NOT_REPORTED] = "USB_NOT_REPORTED",
    [CP_R_MUX_MISSING] = "MUX_MISSING",
    [CP_R_NCM_DOWN] = "NCM_DOWN",
    [CP_R_AIRPLAY_NO_LISTEN] = "AIRPLAY_NO_LISTEN",
    [CP_R_MUX_NO_VERSION] = "MUX_NO_VERSION",
    [CP_R_MUX_READ_ERROR] = "MUX_READ_ERROR",
    [CP_R_MUX_BAD_DATA] = "MUX_BAD_DATA",
    [CP_R_TCP_NO_ANSWER] = "TCP_NO_ANSWER",
    [CP_R_TCP_REFUSED] = "TCP_REFUSED",
    [CP_R_LOCKDOWN_NO_ANSWER] = "LOCKDOWN_NO_ANSWER",
    [CP_R_LOCKDOWN_ERROR] = "LOCKDOWN_ERROR",
    [CP_R_PAIR_FAIL] = "PAIR_FAIL",
    [CP_R_PAIR_REFUSED] = "PAIR_REFUSED",
    [CP_R_TRUST_TIMEOUT] = "TRUST_TIMEOUT",
    [CP_R_TLS_FAIL] = "TLS_FAIL",
    [CP_R_CARKIT_NO_SERVICE] = "CARKIT_NO_SERVICE",
    [CP_R_IAP2_LINK_ENDED] = "IAP2_LINK_ENDED",
    [CP_R_IAP2_RESET] = "IAP2_RESET",
    [CP_R_IAP2_TIMEOUT] = "IAP2_TIMEOUT",
    [CP_R_IAP2_AUTH_FAIL] = "IAP2_AUTH_FAIL",
    [CP_R_IAP2_IDENT_REJECTED] = "IAP2_IDENT_REJECTED",
    [CP_R_UNPLUGGED] = "UNPLUGGED",
    [CP_R_STOPPED] = "STOPPED",
    [CP_R_STOP_AFTER] = "STOP_AFTER",
    [CP_R_PHONE_SILENT] = "PHONE_SILENT",
    [CP_R_AIRPLAY_OVER] = "AIRPLAY_OVER",
    [CP_R_AIRPLAY_NO_CONNECTION] = "AIRPLAY_NO_CONNECTION",
    [CP_R_RELAY_FAIL] = "RELAY_FAIL",
    [CP_R_RELAY_ENDED] = "RELAY_ENDED",
    [CP_R_IAP2_BT_FAIL] = "IAP2_BT_FAIL",
    [CP_R_RANDOM_FAILED] = "RANDOM_FAILED",
    [CP_R_MUX_WRITE_ERROR] = "MUX_WRITE_ERROR",
};

const char* cp_result_name(int result)
{
    return result > 0 && result < CP_R_N && RESULT_NAME[result] ? RESULT_NAME[result] : "UNKNOWN";
}

const char* cp_phase_name(int phase)
{
    return phase >= 0 && phase < PH_N && PHASE_NAME[phase] ? PHASE_NAME[phase] : "?";
}
