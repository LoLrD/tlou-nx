#include "../../../base/runtime/measure.h"
#include "cloth.h"
#include "sizes.h"

enum { ROOM = 1, MENU = 2, STREET = 4, SIZES = 8, ROAD = 16, MOVING = ROOM | MENU, EVERYWHERE = MOVING | STREET };

const MeasurePlace measure_places[] = {
    {"room", "nosave task home-hom-house-daughter-room", "", "scene", 20, ROOM},
    {"menu", "nosave", "6-40/5:options", "boot", 60, MENU},
    {"street", "nosave task home-hom-town-run-start", "scene+4:options", "scene", 20, STREET},
    {"road", "nosave task home-hom-road-suburbs-start", "crowd+1:options", "crowd", 20, ROAD},
    {"sizes-room", "nosave task home-hom-house-daughter-room", "", "scene", 20, SIZES},
    {"sizes-street", "nosave task home-hom-town-run-start", "scene+4:options", "scene", 20, SIZES},
    {"sizes-road", "nosave task home-hom-road-suburbs-start", "crowd+1:options", "crowd", 20, SIZES},
};
const u32 measure_place_count = sizeof measure_places / sizeof *measure_places;

static void small_ones_changed(void) {
    const char *value = option_text(SET_FAST_JOINTS);
    setting_try(SET_LATE_AWAY, value);
    setting_try(SET_SHORT_LISTS, value);
}

const MeasuredSetting measured_settings[] = {
    {SET_EXTRA_WORK, "0", {"3000"}, NULL, EVERYWHERE | ROAD | NO_PICTURE},
    {SET_CLOTH, "3", {"2", "1"}, cloth_changed, MOVING},
    {SET_CORNER_SHADE, "3", {"2", "1"}, sizes_changed, EVERYWHERE | ROAD},
    {SET_SHADOW_SIZE, "100", {"75", "50"}, sizes_changed, EVERYWHERE | ROAD},
    {SET_ANISOTROPY, "8", {"4", "1"}, NULL, EVERYWHERE},
    {SET_SHADOW_DISTANCE, "100", {"50", "25"}, NULL, STREET | ROAD},
    {SET_LATE_SHADOWS, "0", {"1"}, NULL, STREET | ROAD},
    {SET_LATE_PEOPLE, "0", {"1"}, NULL, STREET},
    {SET_FAR_DETAILS, "100", {"75", "50"}, NULL, STREET | ROAD},
    {SET_MOTION_BLUR, "1", {"0"}, NULL, EVERYWHERE},
    {SET_ANTIALIASING, "1", {"2", "0"}, NULL, EVERYWHERE | ROAD},
    {SET_IDLE_SLEEP, "1", {"0"}, NULL, EVERYWHERE | ROAD | NO_PICTURE},
    {SET_SKIP_UNREAD, "1", {"0"}, NULL, EVERYWHERE | NO_PICTURE},
    {SET_JOINED_DEPTH, "1", {"0"}, NULL, ROOM | STREET | ROAD | NO_PICTURE},
    {SET_SKIP_MIRROR, "1", {"0"}, NULL, ROOM | ROAD | NO_PICTURE},
    {SET_SKIP_UNSEEN, "1", {"0"}, NULL, EVERYWHERE | ROAD | NO_PICTURE},
    {SET_FAST_LIGHT, "1", {"0"}, NULL, STREET | ROAD | NO_PICTURE},
    {SET_LATE_GROUND, "1", {"0"}, NULL, STREET | NO_PICTURE},
    {SET_KEEP_OWNERS, "1", {"0"}, NULL, EVERYWHERE | ROAD | NO_PICTURE},
    {SET_LOCK_LOOKS_NS, "3000", {"10000", "0"}, NULL, EVERYWHERE | ROAD | NO_PICTURE},
    {SET_FAST_CONSTANTS, "1", {"0"}, NULL, EVERYWHERE | ROAD | NO_PICTURE},
    {SET_FAST_PITCH, "1", {"0"}, NULL, STREET | NO_PICTURE},
    {SET_CHANGED_VOICES, "1", {"0"}, NULL, STREET | NO_PICTURE},
    {SET_QUIET_EFFECTS, "1", {"0"}, NULL, STREET | NO_PICTURE},
    {SET_SOUND_KEPT_MB, "16", {"0"}, NULL, STREET | NO_PICTURE},
    {SET_LATE_UNSEEN, "1", {"0"}, NULL, STREET | NO_PICTURE},
    {SET_LIGHT_GATE, "1", {"0"}, NULL, STREET | ROAD | NO_PICTURE},
    {SET_FAST_JOINTS, "1", {"0"}, small_ones_changed, STREET | NO_PICTURE},
    {SET_BATCH_MS, "1", {"4", "8"}, NULL, STREET | ROAD | NO_PICTURE},
    {SET_CLEAN_ONCE, "1", {"0"}, NULL, STREET | ROAD | NO_PICTURE},
    {SET_REST_PICTURES, "1", {"0"}, NULL, STREET | ROAD | NO_PICTURE},
    {SET_SHORT_COPIES, "1", {"0"}, NULL, STREET | NO_PICTURE},
    {SET_FOOT_RAYS, "1", {"0", "1", "0"}, NULL, ROAD | NO_PICTURE},
    {SET_UPSCALER, "3", {"2", "1", "0"}, NULL, SIZES},
    {SET_SCENE_HEIGHT, "504", {"720", "648", "576", "540", "432"}, NULL, SIZES},
};
const u32 measured_setting_count = sizeof measured_settings / sizeof *measured_settings;
