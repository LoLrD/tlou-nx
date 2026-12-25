#include "measure.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../gpu/pm4/pm4.h"
#include "../gpu/pm4/render.h"

enum { PARTS = 128, BLOCKS = 32, FRAMES = 1024, SETTINGS_KEPT = 32, ALL = -1, NAMES = 48, LINE = 420, PATH = 1024, CODE_TURNS = 4, CODE_PARTS = 3 };

static const u64 SECOND = 1000000000, MILLION = 1000000, SKIPPED = 2 * SECOND;
static const double SAME_SCENE = 1.05, AT_LIMIT = 17.5, SAME_START = 1.02;

typedef enum { FRAME, GPU, COMMANDS, PROCESSOR, DRAWS, CLOCKS } Clock;
typedef enum { OFF, WAITING, CHANGING, SKIPPING, MEASURING, DONE } State;

typedef struct {
    double mean, error;
} Value;

typedef struct {
    i32 setting;
    u32 level;
    bool usual;
    Value values[CLOCKS];
    double middle, worst, at_limit;
    HostClocks clocks;
} Part;

typedef struct {
    double gain, spread;
} Gain;

typedef struct {
    double values[CLOCKS];
} Turn;

static State state;
static Setting code;
static bool by_code;
static Turn turns[CODE_TURNS];
static u32 turn_count;
static const MeasurePlace *place;
static const char *own[SETTINGS_KEPT];
static Part parts[PARTS];
static u32 part_count, part, frames, blocks, long_frames;
static double samples[CLOCKS][BLOCKS], lengths[FRAMES];
static u64 since, block_since, frame_since, before[CLOCKS], saves_before;
static bool there, docked;
static const char *broken;

static State state_now(void) { return __atomic_load_n(&state, __ATOMIC_ACQUIRE); }
static void state_set(State next) { __atomic_store_n(&state, next, __ATOMIC_RELEASE); }

bool measuring(void) {
    State now = state_now();
    return now != OFF && now != DONE;
}

bool measure_chosen(void) { return place; }

const char *measure_own(Setting setting) {
    for (u32 k = 0; k < measured_setting_count; ++k)
        if (measured_settings[k].setting == setting) return own[k];
    stop("the setting %s is not measured", setting_name(setting));
}

const char *measure_progress(void) {
    static char text[16];
    State now = state_now();
    if (now == DONE) return broken ? "stopped" : "done";
    snprintf(text, sizeof text, "%u/%u", now == WAITING ? 0 : part + 1, part_count);
    return text;
}

static u32 level_count(const MeasuredSetting *one) {
    u32 count = 0;
    while (count < MEASURED_LEVELS && one->levels[count]) ++count;
    return count;
}

static bool counts_here(const MeasuredSetting *one) { return one->places & place->mark; }

static void part_add(i32 setting, u32 level, bool usual) {
    if (part_count == PARTS) stop("more than %d parts to measure", PARTS);
    parts[part_count++] = (Part){.setting = setting, .level = level, .usual = usual};
}

static void parts_plan(void) {
    if (by_code) {
        for (u32 k = 0; k < CODE_PARTS; ++k) part_add(ALL, 0, true);
        return;
    }
    part_add(ALL, 0, true);
    for (i32 k = 0; k < (i32)measured_setting_count; ++k) {
        if (!counts_here(&measured_settings[k])) continue;
        for (u32 level = 0; level < level_count(&measured_settings[k]); ++level) part_add(k, level, false);
        part_add(ALL, 0, true);
    }
    part_add(ALL, 0, false);
    part_add(ALL, 0, true);
}

static void setting_apply(const MeasuredSetting *one, const char *value) {
    if (!strcmp(option_text(one->setting) ?: "", value ?: "")) return;
    setting_try(one->setting, value);
    if (one->changed) one->changed();
}

static void part_apply(const Part *now) {
    for (i32 k = 0; k < (i32)measured_setting_count; ++k) {
        const MeasuredSetting *one = &measured_settings[k];
        if (by_code && one->setting == code) continue;
        const char *value = one->usual;
        if (!now->usual && now->setting == ALL && counts_here(one) && !(one->places & NO_PICTURE)) value = one->levels[level_count(one) - 1];
        if (!now->usual && now->setting == k) value = one->levels[now->level];
        setting_apply(one, value);
    }
}

static void clocks_read(u64 *out) {
    out[FRAME] = host_now();
    out[GPU] = render_busy();
    out[COMMANDS] = host_thread_time();
    out[PROCESSOR] = host_process_time();
    out[DRAWS] = gpu_draws() * MILLION;
}

static Value value_of(const double *from, u32 count) {
    double sum = 0, squares = 0;
    for (u32 k = 0; k < count; ++k) sum += from[k];
    double mean = count ? sum / count : 0;
    for (u32 k = 0; k < count; ++k) squares += (from[k] - mean) * (from[k] - mean);
    return (Value){mean, count > 1 ? sqrt(squares / (count - 1) / count) : 0};
}

static void block_end(void) {
    u64 now[CLOCKS];
    clocks_read(now);
    if (blocks < BLOCKS) {
        for (u32 k = 0; k < CLOCKS; ++k) samples[k][blocks] = (double)(now[k] - before[k]) / MILLION / frames;
        ++blocks;
    }
    memcpy(before, now, sizeof before);
    block_since = now[FRAME];
    frames = 0;
}

static u32 usual_near(u32 from, i32 step) {
    while (!parts[from].usual) from += (u32)step;
    return from;
}

static Gain gain_of(u32 at, Clock clock) {
    u32 first = usual_near(at, -1), last = usual_near(at, 1);
    double share = (double)(at - first) / (last - first);
    const Value *low = &parts[first].values[clock], *high = &parts[last].values[clock], *here = &parts[at].values[clock];
    double usual = low->mean + (high->mean - low->mean) * share;
    double error = sqrt(here->error * here->error + (1 - share) * (1 - share) * low->error * low->error + share * share * high->error * high->error);
    return (Gain){usual - here->mean, 2 * error + fabs(high->mean - low->mean) / 2};
}

static void name_of(const Part *one, char *out, size_t size) {
    if (one->usual) snprintf(out, size, "usual");
    else if (one->setting == ALL) snprintf(out, size, "picture the lowest");
    else snprintf(out, size, "%s %s", setting_name(measured_settings[one->setting].setting), measured_settings[one->setting].levels[one->level]);
}

static void gain_write(char *out, size_t size, Gain gain) {
    snprintf(out, size, "%+.1f, spread %.1f%s", gain.gain, gain.spread, fabs(gain.gain) < gain.spread ? ", not seen" : "");
}

static FILE *table_open(const char *more, const char *way) {
    char path[PATH];
    snprintf(path, sizeof path, "%s", host_settings_file());
    char *name = strrchr(path, '/') + 1;
    snprintf(name, sizeof path - (size_t)(name - path), "measure-%s%s%s.txt", place->name, *more ? "-" : "", more);
    FILE *file = fopen(path, way);
    if (!file && *way != 'r') say("%s was not written", path);
    return file;
}

static void line_put(FILE *file, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void line_put(FILE *file, const char *format, ...) {
    char text[LINE];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    say("MEASURE %s", text);
    if (file) fprintf(file, "%s\n", text);
}

static void part_print(FILE *file, u32 at) {
    const Part *one = &parts[at];
    const Value *values = one->values;
    char name[NAMES], frame[NAMES], gpu[NAMES], processor[NAMES], gain[4 * NAMES] = "";
    name_of(one, name, sizeof name);
    if (!one->usual) {
        gain_write(frame, sizeof frame, gain_of(at, FRAME));
        gain_write(gpu, sizeof gpu, gain_of(at, GPU));
        gain_write(processor, sizeof processor, gain_of(at, PROCESSOR));
        snprintf(gain, sizeof gain, " | gain: GPU %s; all threads %s; frame %s", gpu, processor, frame);
    }
    line_put(file, "%-18s | GPU %5.1f | command thread %5.1f | all threads %5.1f | frame %5.1f middle %5.1f worst 5%% %5.1f, %3.0f%% at the limit | draws %4.0f%s", name, values[GPU].mean, values[COMMANDS].mean, values[PROCESSOR].mean,
             values[FRAME].mean, one->middle, one->worst, one->at_limit, values[DRAWS].mean, gain);
}

static void clocks_put(FILE *file) {
    const HostClocks *first = &parts[0].clocks;
    if (!first->processor) return;
    line_put(file, "clocks: processor %u MHz, video %u MHz, memory %u MHz", first->processor, first->video, first->memory);
    for (u32 k = 1; k < part_count; ++k) {
        const HostClocks *now = &parts[k].clocks;
        if (memcmp(now, first, sizeof *now)) line_put(file, "clocks CHANGED in part %u: processor %u MHz, video %u MHz, memory %u MHz", k + 1, now->processor, now->video, now->memory);
    }
}

static void table_print(FILE *file) {
    line_put(file, "%s, %s, milliseconds a frame. A gain is how much less than the usual parts before and after. Judge by the GPU and all threads", place->name, docked ? "docked" : "in hands");
    for (u32 k = 0; k < part_count; ++k) part_print(file, k);
    clocks_put(file);
}

static double turn_of(u32 which, Clock clock) { return turns[which].values[clock]; }

static void turns_read(void) {
    char line[LINE];
    FILE *file = table_open(setting_name(code), "r");
    while (file && turn_count < CODE_TURNS && fgets(line, sizeof line, file)) {
        double *values = turns[turn_count].values;
        turn_count += sscanf(line, "%*u | GPU %lf | command thread %lf | all threads %lf | frame %lf | draws %lf", &values[GPU], &values[COMMANDS], &values[PROCESSOR], &values[FRAME], &values[DRAWS]) == CLOCKS;
    }
    if (file) fclose(file);
}

static void turn_gain(FILE *file, const char *what, Clock clock) {
    double before = (turn_of(0, clock) + turn_of(2, clock)) / 2, now = (turn_of(1, clock) + turn_of(3, clock)) / 2;
    double spread = (fabs(turn_of(0, clock) - turn_of(2, clock)) + fabs(turn_of(1, clock) - turn_of(3, clock))) / 2;
    char text[NAMES];
    gain_write(text, sizeof text, (Gain){before - now, spread});
    line_put(file, "%s 1 instead of 0, %s: %.1f to %.1f, gain %s", setting_name(code), what, before, now, text);
}

static void turn_end(FILE *table) {
    Turn *now = &turns[turn_count];
    for (u32 k = 0; k < CLOCKS; ++k)
        for (u32 n = 0; n < part_count; ++n) now->values[k] += parts[n].values[k].mean / part_count;
    FILE *file = table_open(setting_name(code), "a");
    line_put(file, "%u | GPU %.2f | command thread %.2f | all threads %.2f | frame %.2f | draws %.1f", turn_count & 1, now->values[GPU], now->values[COMMANDS], now->values[PROCESSOR], now->values[FRAME], now->values[DRAWS]);
    if (++turn_count < CODE_TURNS) {
        line_put(table, "%s: start %u of %d is done, start the game again", setting_name(code), turn_count, CODE_TURNS);
    } else {
        turn_gain(file, "GPU", GPU);
        turn_gain(file, "all threads", PROCESSOR);
        turn_gain(file, "command thread", COMMANDS);
        turn_gain(file, "frame", FRAME);
        double least = turn_of(0, DRAWS), most = least;
        for (u32 k = 1; k < CODE_TURNS; ++k) least = fmin(least, turn_of(k, DRAWS)), most = fmax(most, turn_of(k, DRAWS));
        if (most > least * SAME_START) line_put(file, "the scene was not the same in every start, do not trust these numbers");
    }
    if (file) fclose(file);
}

static bool scene_stayed(void) {
    double least = parts[0].values[DRAWS].mean, most = least;
    for (u32 k = 1; k < part_count; ++k)
        if (parts[k].usual) least = fmin(least, parts[k].values[DRAWS].mean), most = fmax(most, parts[k].values[DRAWS].mean);
    return most <= least * SAME_SCENE;
}

static void finish(void) {
    for (u32 k = 0; k < measured_setting_count; ++k) setting_apply(&measured_settings[k], own[k]);
    FILE *file = table_open("", "w");
    if (broken) line_put(file, "%s: stopped, %s", place->name, broken);
    else table_print(file);
    if (by_code && !broken && scene_stayed()) turn_end(file);
    if (!broken && !scene_stayed()) line_put(file, "the scene did not stay the same, do not trust these numbers");
    line_put(file, "the saves are %s", saves_sum() == saves_before ? "as they were" : "CHANGED");
    line_put(file, "done, the settings of the player are back");
    if (file) fclose(file);
    state_set(DONE);
}

static int longer(const void *a, const void *b) {
    double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
}

static void part_end(void) {
    Part *one = &parts[part];
    host_clocks(&one->clocks);
    for (u32 k = 0; k < CLOCKS; ++k) one->values[k] = value_of(samples[k], blocks);
    qsort(lengths, long_frames, sizeof *lengths, longer);
    one->middle = lengths[long_frames / 2];
    one->worst = lengths[long_frames * 95 / 100];
    u32 fast = 0;
    while (fast < long_frames && lengths[fast] < AT_LIMIT) ++fast;
    one->at_limit = 100.0 * fast / long_frames;
    ++part;
    state_set(CHANGING);
}

static u64 measured_time(void) { return option(SET_MEASURE_SECONDS) * SECOND; }

static void part_begin(u64 now) {
    blocks = frames = long_frames = 0;
    clocks_read(before);
    since = block_since = frame_since = now;
    state_set(MEASURING);
}

static void frame_add(u64 now) {
    if (long_frames < FRAMES) lengths[long_frames++] = (double)(now - frame_since) / 1e6;
    frame_since = now;
    ++frames;
    if (now - block_since >= SECOND) block_end();
    if (now - since >= measured_time()) part_end();
}

static void frame_skip(u64 now) {
    if (now - frame_since >= SECOND) since = now;
    frame_since = now;
    if (now - since >= SKIPPED) part_begin(now);
}

bool measure_event(const char *name) {
    if (!place) return true;
    if (there) return false;
    if (strcmp(name, place->event)) return true;
    there = true;
    since = host_now();
    say("MEASURE %s: the place is there, %u seconds to settle", place->name, place->settle_seconds);
    return true;
}

static void place_ready(void) {
    docked = host_docked();
    say("MEASURE %s: %u parts, %llu seconds, %s", place->name, part_count, part_count * (SKIPPED + measured_time()) / SECOND, docked ? "docked" : "in hands");
    state_set(CHANGING);
}

void measure_frame(void) {
    State now_state = state_now();
    if (now_state == OFF || now_state == DONE) return;
    if (!saves_before) saves_before = saves_sum();
    u64 now = host_now();
    if (now_state == WAITING && there && now - since >= place->settle_seconds * SECOND) place_ready();
    if (now_state == SKIPPING) frame_skip(now);
    if (now_state == MEASURING) frame_add(now);
}

void measure_turn(void) {
    if (state_now() != CHANGING) return;
    gpu_wait_idle();
    if (host_docked() != docked) broken = docked ? "the console was taken from the dock" : "the console was put into the dock";
    if (broken || part == part_count) return finish();
    part_apply(&parts[part]);
    since = frame_since = host_now();
    state_set(SKIPPING);
}

static const MeasurePlace *place_of(const char *name) {
    for (u32 k = 0; k < measure_place_count; ++k)
        if (!strcmp(measure_places[k].name, name)) return &measure_places[k];
    stop("measure: there is no place %s", name);
}

static bool code_start(const char *name) {
    code = 0;
    while (code < SETTING_COUNT && strcasecmp(setting_name(code), name)) ++code;
    if (code == SETTING_COUNT) stop("measure_code: there is no setting %s", name);
    by_code = true;
    turns_read();
    if (turn_count == CODE_TURNS) {
        say("MEASURE %s: %s is measured, all %d starts are done, take measure and measure_code out of the settings", place->name, setting_name(code), CODE_TURNS);
        place = NULL;
        return false;
    }
    return true;
}

static void code_try(void) {
    setting_try(code, turn_count & 1 ? "1" : "0");
    say("MEASURE %s: start %u of %d, %s = %u", place->name, turn_count + 1, CODE_TURNS, setting_name(code), turn_count & 1);
}

void measure_start(void) {
    const char *name = option_text(SET_MEASURE);
    if (!name) return;
    place = place_of(name);
    if (option_text(SET_MEASURE_CODE) && !code_start(option_text(SET_MEASURE_CODE))) return;
    if (measured_setting_count > SETTINGS_KEPT) stop("more than %d settings to measure", SETTINGS_KEPT);
    for (u32 k = 0; k < measured_setting_count; ++k) {
        own[k] = option_text(measured_settings[k].setting);
        setting_try(measured_settings[k].setting, measured_settings[k].usual);
    }
    if (by_code) code_try();
    setting_try(SET_ARGUMENTS, place->arguments);
    setting_try(SET_INPUT, place->input);
    setting_try(SET_FRAME_LIMIT, "60");
    setting_try(SET_GPU_WATCH, "0");
    setting_try(SET_PROFILE_SECONDS, "0");
    parts_plan();
    say("MEASURE %s: waiting for the place", place->name);
    state_set(WAITING);
    measure_event("boot");
}
