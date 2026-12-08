/* SPDX-License-Identifier: GPL-3.0-or-later
 * A380X flight logger: one CSV row per frame (pitch axis: AP loop, elevator, trim, aircraft response)
 * into <X-Plane>/Output/A380X_flightlog_<date>_<time>.csv, from the aircraft load to X-Plane quit.
 * A dataref that does not exist (e.g. A380XAvionics not loaded) logs an empty cell.
 * Build: tools/flight_log/build.sh. Test: tools/flight_log/test_flight_log.c. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "XPLMDataAccess.h"
#include "XPLMPlugin.h"
#include "XPLMProcessing.h"
#include "XPLMUtilities.h"

static const char *const COLUMNS[][2] = {
    {"t", "sim/time/total_running_time_sec"},
    {"dt", "sim/operation/misc/frame_rate_period"},
    {"paused", "sim/time/paused"},
    {"alt_ft", "sim/cockpit2/gauges/indicators/altitude_ft_pilot"},
    {"ias_kt", "sim/flightmodel/position/indicated_airspeed"},
    {"vs_fpm", "sim/flightmodel/position/vh_ind_fpm"},
    {"pitch_deg", "sim/flightmodel/position/theta"},
    {"q_deg_s", "sim/flightmodel/position/Q"},
    {"alpha_deg", "sim/flightmodel/position/alpha"},
    {"nz_g", "sim/flightmodel/forces/g_nrml"},
    {"mass_kg", "sim/flightmodel/weight/m_total"},
    {"yoke_pitch", "sim/joystick/yoke_pitch_ratio"},           /* the AP's order while it owns pitch */
    {"surface_pitch", "sim/flightmodel2/controls/pitch_ratio"},  /* elevator after augmentation, -1..1 */
    {"elev_hyd", "a380x/xp12/hydraulics/elevator_ratio"},
    {"trim", "sim/flightmodel2/controls/elevator_trim"},
    {"trim_cmd", "sim/cockpit2/controls/elevator_trim"},   /* what plugins write; trim follows it */
    {"artstab_pitch", "sim/joystick/artstab_pitch_ratio"},
    {"ovr_artstab", "sim/operation/override/override_artstab"},
    {"xp_auto_trim", "sim/aircraft/overflow/acf_auto_trimEQ"},
    {"xp_airbus_law", "sim/flightmodel2/controls/airbus_law"},   /* X-Plane's built-in FBW: 0 normal, 2 direct */
    {"roll_deg", "sim/flightmodel/position/phi"},
    {"sel_spd_kt", "a380x/xp12/fcu/selected_speed"},
    {"spd_managed", "a380x/xp12/fcu/speed_managed"},
    {"athr_active", "a380x/xp12/fcu/athr_active"},
    {"ap1", "a380x/xp12/fcu/ap1_active"},
    {"ap2", "a380x/xp12/fcu/ap2_active"},
    {"servo_active", "a380x/xp12/fcu/servo_active"},
    {"vertical_mode", "a380x/xp12/fcu/vertical_mode"},
    {"pitch_cmd_deg", "a380x/xp12/fcu/pitch_command_deg"},
    {"pitch_servo", "a380x/xp12/fcu/pitch_servo"},
    {"ths_rate_cmd", "a380x/xp12/fcu/ths_rate_deg_s"},   /* the AP's THS order, deg/s */
    {"sel_alt_ft", "a380x/xp12/fcu/selected_altitude"},
    {"sel_vs_fpm", "a380x/xp12/fcu/selected_vertical_speed"},
    {"fbw_law", "a380x/xp12/fbw/law"},
    {"fbw_mode", "a380x/xp12/fbw/mode"},
    {"fbw_auto_trim", "a380x/xp12/fbw/auto_trim"},
};
#define NCOL (sizeof COLUMNS / sizeof COLUMNS[0])

static XPLMDataRef refs[NCOL];
static FILE *out;
static int resolved;
static float since_flush;

static float log_frame(float elapsed, float since_loop, int counter, void *refcon)
{
    size_t i;
    (void)since_loop; (void)counter; (void)refcon;
    if (!out) return 0;
    if (!resolved) {   /* plugin datarefs exist only once every plugin has started: resolve on the first frame */
        for (i = 0; i < NCOL; ++i) refs[i] = XPLMFindDataRef(COLUMNS[i][1]);
        resolved = 1;
    }
    for (i = 0; i < NCOL; ++i) {
        XPLMDataTypeID type = refs[i] ? XPLMGetDataRefTypes(refs[i]) : 0;
        if (i) fputc(',', out);
        if (type & xplmType_Double) fprintf(out, "%.3f", XPLMGetDatad(refs[i]));
        else if (type & xplmType_Float) fprintf(out, "%.5g", XPLMGetDataf(refs[i]));
        else if (type & xplmType_Int) fprintf(out, "%d", XPLMGetDatai(refs[i]));
    }
    fputc('\n', out);
    if ((since_flush += elapsed) >= 5) { fflush(out); since_flush = 0; }   /* a freeze loses 5 s at most */
    return -1;
}

PLUGIN_API int XPluginStart(char *name, char *sig, char *desc)
{
    strcpy(name, "A380X Flight Log"); strcpy(sig, "a380x.xp12.flightlog");
    strcpy(desc, "Per-frame CSV of the pitch axis (AP, elevator, trim) in Output/");
    XPLMEnableFeature("XPLM_USE_NATIVE_PATHS", 1);   /* else XPLMGetSystemPath gives an HFS "Disk:Users:..." path on Mac */
    return 1;
}

PLUGIN_API int XPluginEnable(void)
{
    char path[1024], stamp[32];
    time_t now = time(NULL);
    size_t i;
    strftime(stamp, sizeof stamp, "%Y%m%d_%H%M%S", localtime(&now));
    XPLMGetSystemPath(path);
    snprintf(path + strlen(path), sizeof path - strlen(path), "Output%sA380X_flightlog_%s.csv", XPLMGetDirectorySeparator(), stamp);
    if (!(out = fopen(path, "w"))) { XPLMDebugString("A380X Flight Log: cannot create the log file\n"); return 0; }
    for (i = 0; i < NCOL; ++i) fprintf(out, i ? ",%s" : "%s", COLUMNS[i][0]);
    fputc('\n', out);
    resolved = 0; since_flush = 0;
    XPLMRegisterFlightLoopCallback(log_frame, -1, NULL);
    snprintf(path + strlen(path), sizeof path - strlen(path), "\n");
    XPLMDebugString("A380X Flight Log: writing "); XPLMDebugString(path);
    return 1;
}

PLUGIN_API void XPluginDisable(void)
{
    XPLMUnregisterFlightLoopCallback(log_frame, NULL);
    if (out) fclose(out);
    out = NULL;
}

PLUGIN_API void XPluginStop(void) {}
PLUGIN_API void XPluginReceiveMessage(XPLMPluginID from, int message, void *param) { (void)from; (void)message; (void)param; }
