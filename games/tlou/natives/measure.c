#include "../../../base/runtime/measure.h"
#include "cloth.h"
#include "sizes.h"

enum { ROOM = 1, MENU = 2, STREET = 4, SIZES = 8, ROAD = 16, CITY = 32, CITY_LIVE = 64, RIDE = 128, DARK = 256, WALLS = 512, RAIN = 1024, SHAFTS = 2048, MOVING = ROOM | MENU, EVERYWHERE = MOVING | STREET, STILL = CITY | RIDE };
enum { DARK_ROUNDS = 6, WALLS_ROUNDS = 6, RAIN_ROUNDS = 6, SHAFTS_ROUNDS = 6, STILL_ROUNDS = 6, LIVE_ROUNDS = 18 };

const MeasurePlace measure_places[] = {
    {"room", "nosave task home-hom-house-daughter-room", "", "scene", 20, .mark = ROOM, .before_seconds = 1},
    {"menu", "nosave", "6-40/5:options", "boot", 60, .mark = MENU},
    {"street", "nosave task home-hom-town-run-start", "pause+0:options", "scene", 20, .mark = STREET, .stance = WORLD_STANDS, .before_seconds = 2},
    {"road", "nosave task home-hom-road-suburbs-start", "pause+0:options", "scene", 20, .mark = ROAD, .stance = WORLD_STANDS, .before_seconds = 75},
    {"sizes-room", "nosave task home-hom-house-daughter-room", "", "scene", 20, .mark = SIZES, .before_seconds = 1},
    {"sizes-street", "nosave task home-hom-town-run-start", "pause+0:options", "scene", 20, .mark = SIZES, .stance = WORLD_STANDS, .before_seconds = 2},
    {"sizes-road", "nosave task home-hom-road-suburbs-start", "pause+0:options", "scene", 20, .mark = SIZES, .stance = WORLD_STANDS, .before_seconds = 75},
    {"city", "nosave task home-hom-town-run-start", "pause+0:options", "scene", 20, .mark = CITY, .rounds = STILL_ROUNDS, .stance = WORLD_STANDS, .before_seconds = 2},
    {"city-live", "nosave task home-hom-town-run-start", "", "live", 10, .mark = CITY_LIVE, .rounds = LIVE_ROUNDS, .stance = WORLD_GOES},
    {"ride", "nosave task home-hom-road-suburbs-start", "pause+0:options", "scene", 20, .mark = RIDE, .rounds = STILL_ROUNDS, .stance = WORLD_STANDS, .before_seconds = 75},
    {"light", "nosave task hunter-city-hun-hotel-basement-maze", "", "scene", 20, .mark = DARK, .rounds = DARK_ROUNDS, .steps_most = 96, .before_seconds = 1},
    {"walls", "nosave task military-city-mil-street-start-alley", "", "scene", 30, .mark = WALLS, .rounds = WALLS_ROUNDS, .before_seconds = 1},
    {"rain", "nosave task outskirts-out-wasteland-street", "", "scene", 20, .mark = RAIN, .rounds = RAIN_ROUNDS, .before_seconds = 1},
    {"shafts", "nosave task suburbs-sub-sewer-old-camp-proper-trapdoor", "", "scene", 20, .mark = SHAFTS, .rounds = SHAFTS_ROUNDS, .before_seconds = 1},
};
const u32 measure_place_count = sizeof measure_places / sizeof *measure_places;

const MeasuredSetting measured_settings[] = {
    {SET_EXTRA_WORK, "0", {"3000"}, NULL, .places = EVERYWHERE | ROAD | STILL | CITY_LIVE | DARK | WALLS | RAIN | SHAFTS | NO_PICTURE},
    {SET_SKIP_FILLED_COPIES, "1", {"0"}, NULL, .places = DARK | NO_PICTURE},
    {SET_SKIP_CLEARED_LOADS, "1", {"0"}, NULL, .places = DARK | RAIN | SHAFTS | NO_PICTURE},
    {SET_SKIP_COVERED, "1", {"0"}, NULL, .places = WALLS | NO_PICTURE},
    {SET_SKIP_COVERED_WORLD, "1", {"0"}, NULL, .places = WALLS | NO_PICTURE},
    {SET_SKIP_COVERED_THINGS, "1", {"0"}, NULL, .places = WALLS | NO_PICTURE},
    {SET_COVERED_RESTS, "1", {"0"}, NULL, .places = WALLS | CITY | NO_PICTURE, .warm_seconds = 4},
    {SET_SHADOWS, "1", {"2", "3"}, sizes_changed, .places = EVERYWHERE | ROAD},
    {SET_DENSITY, "1", {"2"}, NULL, .places = STREET | ROAD},
    {SET_DETAILS, "1", {"2", "3"}, cloth_changed, .places = EVERYWHERE | ROAD},
    {SET_ANTIALIASING, "1", {"2", "0"}, NULL, .places = EVERYWHERE | ROAD},
    {SET_BOUNCED_LIGHT, "1", {"0"}, NULL, .places = DARK},
    {SET_CROWD, "0", {"30"}, NULL, .places = WHOLE_STREET},
    {SET_IDLE_SLEEP, "1", {"0"}, NULL, .places = EVERYWHERE | ROAD | CITY_LIVE | NO_PICTURE, .group = "locks"},
    {SET_SKIP_UNSEEN, "1", {"0"}, NULL, .places = EVERYWHERE | ROAD | RIDE | CITY_LIVE | NO_PICTURE, .group = "unseen"},
    {SET_KEEP_OWNERS, "1", {"0"}, NULL, .places = EVERYWHERE | ROAD | CITY_LIVE | NO_PICTURE, .group = "locks"},
    {SET_LOCK_LOOKS_NS, "3000", {"10000", "0"}, NULL, .places = EVERYWHERE | ROAD | CITY_LIVE | NO_PICTURE, .group = "locks"},
    {SET_FAST_PITCH, "1", {"0"}, NULL, .places = CITY_LIVE | NO_PICTURE, .group = "sound"},
    {SET_CHANGED_VOICES, "1", {"0"}, NULL, .places = CITY_LIVE | NO_PICTURE, .group = "sound"},
    {SET_QUIET_EFFECTS, "1", {"0"}, NULL, .places = CITY_LIVE | NO_PICTURE, .group = "sound"},
    {SET_SOUND_KEPT_MB, "32", {"0"}, NULL, .places = CITY_LIVE | NO_PICTURE, .group = "sound"},
    {SET_LATE_MUFFLING, "1", {"0"}, NULL, .places = CITY_LIVE | NO_PICTURE, .group = "sound"},
    {SET_LIGHT_GATE, "1", {"0"}, NULL, .places = STREET | ROAD | CITY_LIVE | NO_PICTURE, .group = "locks"},
    {SET_QUICK_HEAP, "1", {"0"}, NULL, .places = STREET | ROAD | CITY_LIVE | NO_PICTURE, .group = "locks"},
    {SET_LATE_SKINNING, "0", {"1"}, NULL, .places = STILL | CITY_LIVE | WALLS | NO_PICTURE, .group = "meshes and dust"},
    {SET_LATE_SOONER, "1", {"0"}, NULL, .places = CITY_LIVE | NO_PICTURE, .group = "meshes and dust", .warm_seconds = 4},
    {SET_BATCH_MS, "1", {"4", "8"}, NULL, .places = STREET | ROAD | NO_PICTURE},
    {SET_MEND_PICTURES, "0", {"1"}, NULL, .places = STREET | ROAD | STILL | NO_PICTURE},
    {SET_EXACT_WAITS, "1", {"0"}, NULL, .places = STREET | ROAD | STILL | CITY_LIVE | WALLS | DARK | NO_PICTURE, .group = "waits"},
    {SET_FAST_COMPUTE, "1", {"0"}, NULL, .places = STILL | NO_PICTURE},
    {SET_UPSCALER, "3", {"2", "1", "0"}, NULL, .places = SIZES},
    {SET_SCENE_HEIGHT, "504", {"720", "648", "576", "540", "432"}, NULL, .places = SIZES},
};
const u32 measured_setting_count = sizeof measured_settings / sizeof *measured_settings;
