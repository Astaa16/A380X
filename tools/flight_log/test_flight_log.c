/* Offline check of flight_log.c with stub XPLM calls: header, float/double/int cells, an empty cell for a
 * missing dataref, one row per frame. Run: tools/flight_log/build.sh (it runs this first). */
#include <assert.h>
#include <stdlib.h>
#include "flight_log.c"

static char dir[512];
static float theta = 2.5f;
XPLMDataRef XPLMFindDataRef(const char *name)
{
    if (!strcmp(name, "sim/flightmodel/position/theta")) return (XPLMDataRef)1;
    if (!strcmp(name, "a380x/xp12/fcu/ap1_active")) return (XPLMDataRef)2;
    if (!strcmp(name, "sim/cockpit2/gauges/indicators/altitude_ft_pilot")) return (XPLMDataRef)3;
    return NULL;
}
XPLMDataTypeID XPLMGetDataRefTypes(XPLMDataRef r)
{ return r == (XPLMDataRef)1 ? xplmType_Float : r == (XPLMDataRef)2 ? xplmType_Int | xplmType_Float : xplmType_Double; }
float XPLMGetDataf(XPLMDataRef r) { return r == (XPLMDataRef)1 ? theta : 1; }
double XPLMGetDatad(XPLMDataRef r) { (void)r; return 4600.25; }
int XPLMGetDatai(XPLMDataRef r) { (void)r; return 1; }
void XPLMRegisterFlightLoopCallback(XPLMFlightLoop_f f, float t, void *c) { (void)f; (void)t; (void)c; }
void XPLMUnregisterFlightLoopCallback(XPLMFlightLoop_f f, void *c) { (void)f; (void)c; }
void XPLMGetSystemPath(char *path) { strcpy(path, dir); }
const char *XPLMGetDirectorySeparator(void) { return "/"; }
void XPLMDebugString(const char *s) { (void)s; }
static int native_paths;
void XPLMEnableFeature(const char *f, int on) { native_paths = !strcmp(f, "XPLM_USE_NATIVE_PATHS") && on; }

int main(int argc, char **argv)
{
    char line[2048], cmd[1200]; FILE *f; int rows = 0;
    assert(argc == 2);
    snprintf(dir, sizeof dir, "%s/", argv[1]);
    snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%sOutput'", argv[1], dir); assert(!system(cmd));
    { char n[256], s[256], d[256]; assert(XPluginStart(n, s, d) && native_paths); }
    assert(XPluginEnable());
    assert(log_frame(.05f, 0, 1, NULL) == -1);
    theta = -1.25f; log_frame(.05f, 0, 2, NULL);
    XPluginDisable();
    snprintf(cmd, sizeof cmd, "cat %sOutput/A380X_flightlog_*.csv", dir);
    assert((f = popen(cmd, "r")));
    assert(fgets(line, sizeof line, f) && !strncmp(line, "t,dt,paused,alt_ft,", 19));
    while (fgets(line, sizeof line, f)) {
        char *c = line; int col = 0;
        const char *pitch = rows ? "-1.25" : "2.5";
        for (; col < 6; ++col) c = strchr(c, ',') + 1;   /* to pitch_deg */
        assert(!strncmp(c, pitch, strlen(pitch)) && c[strlen(pitch)] == ',');
        assert(!strncmp(line, ",,,4600.250,", 12));     /* missing t/dt/paused empty, double alt */
        assert(strstr(line, ",1,,,"));                   /* ap1 int, then missing ap2 / servo_active */
        ++rows;
    }
    pclose(f);
    assert(rows == 2);
    puts("flight log: header, float/double/int cells, empty missing cells, one row per frame passed");
    return 0;
}
