#include "../../../base/runtime/measure.h"
#include "cloth.h"
#include "sizes.h"

enum { ROOM = 1, MENU = 2, STREET = 4, SIZES = 8, MOVING = ROOM | MENU, EVERYWHERE = MOVING | STREET };

const MeasurePlace measure_places[] = {
    {"room", "nosave task home-hom-house-daughter-room", "", "scene", 20, ROOM},
    {"menu", "nosave", "6-40/5:options", "boot", 60, MENU},
    {"street", "nosave task home-hom-town-run-start", "scene+4:options", "scene", 20, STREET},
    {"sizes-room", "nosave task home-hom-house-daughter-room", "", "scene", 20, SIZES},
    {"sizes-street", "nosave task home-hom-town-run-start", "scene+4:options", "scene", 20, SIZES},
};
const u32 measure_place_count = sizeof measure_places / sizeof *measure_places;

const MeasuredSetting measured_settings[] = {
    {SET_CLOTH, "3", {"2", "1"}, cloth_changed, MOVING},
    {SET_CORNER_SHADE, "3", {"2", "1"}, sizes_changed, EVERYWHERE},
    {SET_SHADOW_SIZE, "100", {"75", "50"}, sizes_changed, EVERYWHERE},
    {SET_ANISOTROPY, "8", {"4", "1"}, NULL, EVERYWHERE},
    {SET_SHADOW_DISTANCE, "100", {"50", "25"}, NULL, STREET},
    {SET_FAR_DETAILS, "100", {"75", "50"}, NULL, STREET},
    {SET_MOTION_BLUR, "1", {"0"}, NULL, EVERYWHERE},
    {SET_IDLE_SLEEP, "0", {"1", "0", "1"}, NULL, EVERYWHERE},
    {SET_SKIP_UNREAD, "0", {"1", "0", "1"}, NULL, EVERYWHERE},
    {SET_SKIP_UNSEEN, "0", {"1", "0", "1"}, NULL, EVERYWHERE},
    {SET_FAST_LIGHT, "0", {"1", "0", "1"}, NULL, STREET},
    {SET_FAST_PITCH, "1", {"0"}, NULL, STREET},
    {SET_CHANGED_VOICES, "1", {"0"}, NULL, STREET},
    {SET_QUIET_EFFECTS, "1", {"0"}, NULL, STREET},
    {SET_SOUND_KEPT_MB, "16", {"0"}, NULL, STREET},
    {SET_UPSCALER, "3", {"2", "1", "0"}, NULL, SIZES},
    {SET_SCENE_HEIGHT, "504", {"720", "648", "576", "540", "432"}, NULL, SIZES},
};
const u32 measured_setting_count = sizeof measured_settings / sizeof *measured_settings;
