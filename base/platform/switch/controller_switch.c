#include "host.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

enum { SIDES = 2, LOW_HZ = 160, HIGH_HZ = 320 };

typedef struct {
    HidNpadIdType id;
    u32 style;
    s32 sides;
} Controller;

static const struct {
    u32 style;
    s32 sides;
    const char *name;
} kinds[] = {
    {HidNpadStyleTag_NpadFullKey, 2, "Pro Controller"},
    {HidNpadStyleTag_NpadJoyDual, 2, "two Joy-Con"},
    {HidNpadStyleTag_NpadJoyLeft, 1, "the left Joy-Con"},
    {HidNpadStyleTag_NpadJoyRight, 1, "the right Joy-Con"},
    {HidNpadStyleTag_NpadHandheld, 2, "the console in hands"},
};

static Controller controller_now(void) {
    static const HidNpadIdType places[] = {HidNpadIdType_No1, HidNpadIdType_Handheld};
    for (size_t place = 0; place < sizeof places / sizeof *places; ++place)
        for (size_t kind = 0; kind < sizeof kinds / sizeof *kinds; ++kind)
            if (hidGetNpadStyleSet(places[place]) & kinds[kind].style) return (Controller){places[place], kinds[kind].style, kinds[kind].sides};
    return (Controller){0};
}

static bool same(const Controller *a, const Controller *b) { return a->id == b->id && a->style == b->style; }

static void tell(const char *what, const Controller *controller, Result result) {
    char text[96];
    for (size_t kind = 0; kind < sizeof kinds / sizeof *kinds; ++kind)
        if (kinds[kind].style == controller->style) host_log(text, (size_t)snprintf(text, sizeof text, "%s of %s: %#x\n", what, kinds[kind].name, result));
}

void host_rumble(HostRumble wanted) {
    static Controller known;
    static HidVibrationDeviceHandle motors[SIDES];
    static HidVibrationValue sent;
    static bool ready, settled;
    Controller now = controller_now();
    if (!now.sides || (!known.sides && wanted.low <= 0 && wanted.high <= 0)) return;
    if (!ready || !same(&now, &known)) {
        Result result = hidInitializeVibrationDevices(motors, now.sides, now.id, now.style);
        if (!same(&now, &known)) tell("vibration", &now, result);
        ready = R_SUCCEEDED(result), settled = false, known = now;
    }
    const HidVibrationValue value = {wanted.low, LOW_HZ, wanted.high, HIGH_HZ}, both[SIDES] = {value, value};
    if (!ready || (settled && !memcmp(&value, &sent, sizeof value))) return;
    settled = R_SUCCEEDED(hidSendVibrationValues(motors, both, now.sides));
    sent = value;
}

bool host_focused(void) { return appletGetFocusState() == AppletFocusState_InFocus; }

static float shaken(const HidVector *force) { return fabsf(sqrtf(force->x * force->x + force->y * force->y + force->z * force->z) - 1); }

static bool sensors_start(HidSixAxisSensorHandle *sensors, const Controller *controller, s32 count) {
    Result result = hidGetSixAxisSensorHandles(sensors, count, controller->id, controller->style);
    for (s32 side = 0; side < count && R_SUCCEEDED(result); ++side) result = hidStartSixAxisSensor(sensors[side]);
    tell("motion sensor", controller, result);
    return R_SUCCEEDED(result);
}

bool host_motion(HostMotion *out) {
    static Controller known;
    static HidSixAxisSensorHandle sensors[SIDES];
    static bool ready;
    Controller now = controller_now();
    s32 count = now.style == HidNpadStyleTag_NpadJoyDual ? SIDES : 1;
    if (!now.sides) return false;
    if (!same(&now, &known)) ready = sensors_start(sensors, &now, count), known = now;
    HidSixAxisSensorState state, best;
    bool found = false;
    for (s32 side = count - 1; side >= 0 && ready; --side) {
        if (!hidGetSixAxisSensorStates(sensors[side], &state, 1) || !(state.attributes & HidSixAxisSensorAttribute_IsConnected)) continue;
        if (!found) best = state;
        else if (shaken(&state.acceleration) > shaken(&best.acceleration)) best.acceleration = state.acceleration;
        found = true;
    }
    if (!found) return false;
    const HidVector *force = &best.acceleration, *turn = &best.angular_velocity;
    const float circle = 2 * (float)M_PI;
    *out = (HostMotion){{-force->x, -force->z, force->y}, {turn->x * circle, turn->z * circle, -turn->y * circle}};
    return true;
}
