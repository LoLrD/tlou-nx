#include "measure.h"
#include "keys_table.h"
#include "stopwatch.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../gpu/pm4/pm4.h"
#include "../gpu/pm4/render.h"

enum { PARTS = 640, BLOCKS = 32, FRAMES = 1024, SETTINGS_KEPT = 96, ALL = -1, NOTHING = -2, NAMES = 48, LINE = 420, PATH = 1024, CODE_TURNS = 4, CODE_PARTS = 3, STEP_LINE = 8192 };
enum { TESTS = 32, ROUND_SECONDS = 2, ROUND_SKIPPED = 1, LEAST_ROUNDS = 4, CHOSEN_SECONDS = 240, PLACES = 4 };

static const u64 SECOND = 1000000000, MINUTE = 60 * SECOND, MILLION = 1000000, SKIPPED = 2 * SECOND, LOST = 300 * SECOND, STEP_SKIPPED = SECOND / 2, STEP_MEASURED = 2 * SECOND, TURN_TAKES = SECOND / 10;
static const double SAME_SCENE = 1.05, AT_LIMIT = 17.5, SAME_START = 1.02, SURE_OF_FOUR = 2.5, SCENE_GONE = 0.6, SCENE_MOVED = 0.2;

typedef enum { FRAME, GPU, COMMANDS, PROCESSOR, DRAWS, CLOCKS } Clock;
typedef enum { OFF, WAITING, CHANGING, SKIPPING, MEASURING, DONE } State;

typedef struct {
    double mean, error;
} Value;

typedef struct {
    i32 setting;
    u32 level;
    bool usual, alone;
    u32 people, frames;
    Value values[CLOCKS];
    double middle, worst, slow, seconds, turn, at_limit;
    HostClocks clocks;
} Part;

typedef struct {
    double gain, spread;
} Gain;

typedef struct {
    double values[CLOCKS];
} Turn;

typedef struct {
    i32 setting;
    bool alone;
    u32 rounds;
    Gain worth[CLOCKS];
} Test;

static const GameSetting quiet[] = {{SET_FRAME_LIMIT, "60"}, {SET_GPU_WATCH, "0"}, {SET_PROFILE_SECONDS, "0"}};
enum { QUIET = sizeof quiet / sizeof *quiet };

static const char STEP_END[] = " end\n";
static const char *own_quiet[QUIET];
static State state;
static Setting code;
static u32 phase;
static bool by_code;
static const char *launch;
static u32 written;
static bool opened;
static char picture_before[512];
static u64 ended;
static Turn turns[CODE_TURNS];
static u32 turn_count;
static const MeasurePlace *place;
static u64 places_time[PLACES + 1];
static Test tests[TESTS];
static u32 test_count;
static const char *own[SETTINGS_KEPT];
static Part parts[PARTS];
static u32 part_count, part, frames, blocks, long_frames;
static double samples[CLOCKS][BLOCKS], lengths[FRAMES];
static u64 asked, since, block_since, frame_since, before[CLOCKS], saves_before;
static u32 stops;
static bool there, docked;
static const char *broken, *remark;
static u64 came, came_played;

static bool by_rounds(void) { return place->rounds && !by_code && !launch; }

static State state_now(void) { return __atomic_load_n(&state, __ATOMIC_ACQUIRE); }
static void state_set(State next) { __atomic_store_n(&state, next, __ATOMIC_RELEASE); }

bool measuring(void) {
    State now = state_now();
    return now != OFF && now != DONE;
}

bool measure_chosen(void) { return place; }
bool measure_pictures(void) { return place && !place->rounds; }

const char *measure_own(Setting setting) {
    for (u32 k = 0; k < measured_setting_count; ++k)
        if (measured_settings[k].setting == setting) return own[k];
    stop("the setting %s is not measured", setting_name(setting));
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

static bool together(const MeasuredSetting *one, const MeasuredSetting *other) { return one == other || (one->group && other->group && !strcmp(one->group, other->group)); }

static bool leads(i32 setting) {
    for (i32 k = 0; k < setting; ++k)
        if (counts_here(&measured_settings[k]) && together(&measured_settings[k], &measured_settings[setting])) return false;
    return counts_here(&measured_settings[setting]);
}

static bool is_extra(i32 setting) { return setting >= 0 && measured_settings[setting].setting == SET_EXTRA_WORK; }

static void test_add(i32 setting, bool alone) {
    if (test_count == TESTS) stop("more than %d tests to measure", TESTS);
    tests[test_count++] = (Test){.setting = setting, .alone = alone};
}

static bool asked_for(const char *name) {
    size_t size = strlen(name);
    for (const char *at = option_text(SET_MEASURE_ONLY); at; at = strchr(at, ',') ? strchr(at, ',') + 1 : NULL) {
        at += strspn(at, " ");
        if (!strncasecmp(at, name, size) && !at[size + strspn(at + size, " ")]) return true;
        if (!strncasecmp(at, name, size) && at[size + strspn(at + size, " ")] == ',') return true;
    }
    return false;
}

static bool chosen_in(const MeasurePlace *where) {
    for (u32 k = 0; k < measured_setting_count; ++k) {
        const MeasuredSetting *one = &measured_settings[k];
        if (one->places & where->mark && (asked_for(setting_name(one->setting)) || (one->group && asked_for(one->group)))) return true;
    }
    return false;
}

static const MeasurePlace *place_of(const char *name) {
    for (u32 k = 0; k < measure_place_count; ++k)
        if (!strcmp(measure_places[k].name, name)) return &measure_places[k];
    stop("measure: there is no place %s", name);
}

static const MeasurePlace *place_after(const MeasurePlace *where) {
    if (!where->next || by_code || !(where->rounds || launch)) return NULL;
    const MeasurePlace *next = place_of(where->next);
    return !launch && option_text(SET_MEASURE_ONLY) && !chosen_in(next) ? NULL : next;
}

static void tests_plan(void) {
    test_count = 0;
    bool chosen = option_text(SET_MEASURE_ONLY);
    for (i32 k = 0; k < (i32)measured_setting_count; ++k) {
        const MeasuredSetting *one = &measured_settings[k];
        if (leads(k) && (!chosen || is_extra(k) || (one->group && asked_for(one->group)))) test_add(k, false);
        if (chosen && counts_here(one) && asked_for(setting_name(one->setting))) test_add(k, true);
    }
    if (!chosen) test_add(ALL, false);
    test_add(NOTHING, false);
}

static u32 warm_seconds(i32 setting, bool alone) { return alone ? measured_settings[setting].warm_seconds : 0; }

static u32 round_seconds(void) {
    u32 seconds = 0;
    for (u32 k = 0; k < test_count; ++k) seconds += 2 * (ROUND_SKIPPED + ROUND_SECONDS) + warm_seconds(tests[k].setting, tests[k].alone);
    return seconds;
}

static u32 rounds(void) {
    bool chosen = option_text(SET_MEASURE_ONLY);
    if (option(SET_MEASURE_SECONDS) < ROUND_SECONDS || (chosen && !chosen_in(place))) return 1;
    u32 usual = 2, most = CHOSEN_SECONDS / round_seconds();
    for (i32 k = 0; k < (i32)measured_setting_count; ++k) usual += leads(k);
    u32 count = place->rounds * usual / test_count;
    return !chosen || count < most ? count : most ? most : 1;
}

static void rounds_plan(void) {
    tests_plan();
    part_add(ALL, 0, true);
    for (u32 round = 0; round < rounds(); ++round)
        for (u32 k = 0; k < test_count; ++k) {
            const Test *test = &tests[(k + round) % test_count];
            part_add(test->setting, test->setting < 0 ? 0 : level_count(&measured_settings[test->setting]) - 1, false);
            parts[part_count - 1].alone = test->alone;
            part_add(ALL, 0, true);
        }
}

static void parts_plan(void) {
    part = part_count = 0;
    if (by_rounds()) return rounds_plan();
    if (by_code || launch) {
        for (u32 k = 0; k < (launch ? keys_steps() : CODE_PARTS); ++k) part_add(ALL, 0, true);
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

static bool is_left(i32 k) { return !place->rounds && measured_settings[k].places & WHOLE_STREET; }
static bool is_players(i32 k) { return place->rounds && (setting_of_picture(measured_settings[k].setting) || (launch && !(measured_settings[k].places & (NO_PICTURE | WHOLE_STREET)))); }
static const char *usual_in(i32 k) { return is_players(k) ? own[k] : measured_settings[k].usual; }

static const char *value_in(const Part *now, i32 k) {
    const MeasuredSetting *one = &measured_settings[k];
    const char *usual = usual_in(k);
    if (now->usual || now->setting == NOTHING || !counts_here(one)) return usual;
    const char *last = one->levels[level_count(one) - 1];
    if (now->setting == k) return one->levels[now->level];
    if (now->setting == ALL) return by_rounds() ? one->setting != SET_EXTRA_WORK ? last : usual : one->places & NO_PICTURE ? usual : last;
    return by_rounds() && !now->alone && together(one, &measured_settings[now->setting]) ? last : usual;
}

static void part_apply(const Part *now) {
    for (i32 k = 0; k < (i32)measured_setting_count; ++k)
        if (!is_left(k) && (!by_code || measured_settings[k].setting != code)) setting_apply(&measured_settings[k], value_in(now, k));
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

static int longer(const void *a, const void *b) {
    double first = *(const double *)a, second = *(const double *)b;
    return (first > second) - (first < second);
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
        if (memcmp(now, &parts[k - 1].clocks, sizeof *now)) line_put(file, "clocks CHANGED in part %u: processor %u MHz, video %u MHz, memory %u MHz", k + 1, now->processor, now->video, now->memory);
    }
}

static void table_print(FILE *file) {
    line_put(file, "%s, %s, milliseconds a frame. A gain is how much less than the usual parts before and after. Judge by the GPU and all threads", place->name, docked ? "docked" : "in hands");
    for (u32 k = 0; k < part_count; ++k) part_print(file, k);
    clocks_put(file);
}

static const char *test_name(const Test *test) {
    if (test->setting == ALL) return "everything";
    if (test->setting == NOTHING) return "nothing, a check";
    if (is_extra(test->setting)) return "3 ms of extra work, a check";
    const MeasuredSetting *one = &measured_settings[test->setting];
    return one->group && !test->alone ? one->group : setting_name(one->setting);
}

static double draws_usual(void) {
    static double draws[PARTS];
    u32 count = 0;
    for (u32 k = 0; k < part_count; ++k)
        if (parts[k].usual) draws[count++] = parts[k].values[DRAWS].mean;
    qsort(draws, count, sizeof *draws, longer);
    return draws[count / 2];
}

static bool scene_there(u32 at, double draws) {
    for (u32 k = at - 1; k <= at + 1; ++k)
        if (parts[k].values[DRAWS].mean < draws * SCENE_GONE) return false;
    return fabs(parts[at - 1].values[DRAWS].mean - parts[at + 1].values[DRAWS].mean) < draws * SCENE_MOVED;
}

static double sure(u32 count) { return 3 + 12.0 / (count - 1); }

static void test_count_up(Test *test, double draws) {
    static double worth[CLOCKS][PARTS];
    test->rounds = 0;
    for (u32 at = 1; at < part_count; at += 2) {
        if (parts[at].setting != test->setting || parts[at].alone != test->alone || !scene_there(at, draws)) continue;
        for (Clock clock = 0; clock < CLOCKS; ++clock) worth[clock][test->rounds] = parts[at].values[clock].mean - (parts[at - 1].values[clock].mean + parts[at + 1].values[clock].mean) / 2;
        ++test->rounds;
    }
    for (Clock clock = 0; clock < CLOCKS && test->rounds > 1; ++clock) {
        Value value = value_of(worth[clock], test->rounds);
        test->worth[clock] = (Gain){value.mean, value.error * sure(test->rounds)};
    }
}

static const char *verdict(const Test *test) {
    if (test->rounds < LEAST_ROUNDS) return "TOO FEW ROUNDS";
    bool helps = false, harms = false;
    for (Clock clock = 0; clock < DRAWS; ++clock) {
        const Gain *worth = &test->worth[clock];
        helps |= worth->gain > worth->spread;
        harms |= worth->gain < -worth->spread;
    }
    if (test->setting == NOTHING) return helps || harms ? "WRONG, DO NOT TRUST THIS TABLE" : "as it must be";
    if (is_extra(test->setting)) return fabs(test->worth[COMMANDS].gain - 3) > fmax(test->worth[COMMANDS].spread, 1) ? "WRONG, DO NOT TRUST THIS TABLE" : "as it must be";
    return helps && harms ? "HELPS AND HARMS" : helps ? "HELPS" : harms ? "HARMS" : "not seen";
}

static void test_print(FILE *file, const Test *test) {
    const Gain *worth = test->worth;
    line_put(file, "%-9s | %-28s | GPU %+5.1f +-%4.1f | command thread %+5.1f +-%4.1f | all threads %+6.1f +-%4.1f | frame %+5.1f +-%4.1f | draws %+5.0f | %2u rounds | %s", place->name, test_name(test), worth[GPU].gain, worth[GPU].spread, worth[COMMANDS].gain, worth[COMMANDS].spread,
             worth[PROCESSOR].gain, worth[PROCESSOR].spread, worth[FRAME].gain, worth[FRAME].spread, worth[DRAWS].gain, test->rounds, verdict(test));
}

static void group_print(FILE *file, const Test *test) {
    char names[LINE] = "";
    for (i32 k = 0; k < (i32)measured_setting_count; ++k)
        if (counts_here(&measured_settings[k]) && together(&measured_settings[k], &measured_settings[test->setting])) snprintf(names + strlen(names), sizeof names - strlen(names), " %s", setting_name(measured_settings[k].setting));
    line_put(file, "  %s:%s", test_name(test), names);
}

static void rounds_print(FILE *file) {
    double draws = draws_usual(), usual[CLOCKS] = {0}, at_limit = 0;
    u32 count = 0, people = 0, least = ~0u, most = 0;
    for (u32 k = 0; k < part_count; k += 2) {
        if (parts[k].values[DRAWS].mean < draws * SCENE_GONE) continue;
        for (Clock clock = 0; clock < CLOCKS; ++clock) usual[clock] += parts[k].values[clock].mean;
        at_limit += parts[k].at_limit, people += parts[k].people;
        least = parts[k].people < least ? parts[k].people : least, most = parts[k].people > most ? parts[k].people : most;
        ++count;
    }
    line_put(file, "%s, %s, milliseconds a frame: how much longer it takes without the faster way, by %u rounds of %u tests", place->name, docked ? "docked" : "in hands", rounds(), test_count);
    line_put(file, "usual | GPU %.1f | command thread %.1f | all threads %.1f | frame %.1f, %.0f%% at the limit | draws %.0f | people %u, from %u to %u | %u of %u parts, the others had no scene", usual[GPU] / count, usual[COMMANDS] / count, usual[PROCESSOR] / count, usual[FRAME] / count,
             at_limit / count, usual[DRAWS] / count, people / count, least, most, count, part_count / 2 + 1);
    for (u32 k = 0; k < test_count; ++k) test_count_up(&tests[k], draws), test_print(file, &tests[k]);
    for (u32 k = 0; k < test_count; ++k)
        if (tests[k].setting >= 0 && !tests[k].alone && measured_settings[tests[k].setting].group) group_print(file, &tests[k]);
    clocks_put(file);
}

static FILE *steps_open(const char *way) {
    char more[NAMES];
    snprintf(more, sizeof more, "keys-%s", launch);
    return table_open(more, way);
}

static bool ends_with(const char *line, const char *end) {
    size_t size = strlen(line), last = strlen(end);
    return size >= last && !strcmp(line + size - last, end);
}

static u32 steps_found(void) {
    static char line[STEP_LINE];
    u32 found = 0;
    *picture_before = 0;
    FILE *file = steps_open("r");
    while (file && fgets(line, sizeof line, file)) {
        if (!strncmp(line, "columns ", 8) && !keys_named(line + 8)) stop("measure_table: measure-%s-keys-%s.txt was made with other columns, move it away", place->name, launch);
        if (!strncmp(line, "picture ", 8)) snprintf(picture_before, sizeof picture_before, "%.*s", (int)strcspn(line, "\r\n"), line);
        found += !strncmp(line, "step=", 5) && ends_with(line, STEP_END);
    }
    if (file) fclose(file);
    return found;
}

static void steps_title(FILE *file) {
    if (written) {
        fprintf(file, "\nagain from step %u, %s\n", written + 1, docked ? "docked" : "in hands");
        return;
    }
    char picture[sizeof picture_before];
    picture_line(picture, sizeof picture);
    fprintf(file, "%s, table %s, %u steps, %s\n%s\ncolumns", place->name, launch, keys_steps(), docked ? "docked" : "in hands", picture);
    keys_names_write(file);
}

static void step_write(const Part *one) {
    FILE *file = steps_open(written ? "a" : "w");
    if (!file) return;
    if (!opened) steps_title(file);
    opened = true;
    keys_step_write(file, written);
    fprintf(file, " turn=%.0f seconds=%.4f frames=%u frame=%.4f slow=%.4f gpu=%.4f commands=%.4f all=%.4f draws=%.1f people=%u clocks=%u/%u/%u", one->turn, one->seconds, one->frames, one->values[FRAME].mean, one->slow, one->values[GPU].mean, one->values[COMMANDS].mean, one->values[PROCESSOR].mean, one->values[DRAWS].mean,
            one->people, one->clocks.processor, one->clocks.video, one->clocks.memory);
    stopwatch_write(file, one->frames);
    fprintf(file, "%s", STEP_END);
    fclose(file);
    ++written;
}

static void steps_end(void) {
    FILE *file = steps_open("a");
    line_put(file, "%s: %u of %u steps of table %s are done%s%s", place->name, written, keys_steps(), launch, broken ? ", stopped: " : "", broken ? broken : "");
    if (written < keys_steps()) remark = "a part is measured, start the game again";
    if (file) fclose(file);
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
    double spread = SURE_OF_FOUR * hypot(turn_of(0, clock) - turn_of(2, clock), turn_of(1, clock) - turn_of(3, clock));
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

static void place_end(void) {
    if (launch) return steps_end();
    FILE *file = table_open("", "w");
    rounds_print(file);
    if (file) fclose(file);
}

static void steps_continue(void) {
    opened = false;
    part = written = steps_found();
    u32 end = place->steps_most ? (part / place->steps_most + 1) * place->steps_most : part_count;
    if (end < part_count) part_count = end;
}

static void place_plan(u32 which) {
    if (launch) keys_choose(which);
    parts_plan();
    if (launch) steps_continue();
}

static void steps_tell(void) {
    if (launch && part) say("MEASURE %s: %u of %u steps of table %s are there already", place->name, part, keys_steps(), launch);
}

static void place_next(void) {
    place_end();
    place = place_after(place);
    place_plan(++phase);
    steps_tell();
    came = since = host_now(), came_played = measure_game_time();
    ended = 0;
    stance_ask();
    say("MEASURE %s: the next place, %u seconds to settle", place->name, place->settle_seconds);
    state_set(WAITING);
    input_part(place->event);
}

static void finish(void) {
    for (i32 k = 0; k < (i32)measured_setting_count; ++k)
        if (!is_left(k)) setting_apply(&measured_settings[k], own[k]);
    for (u32 k = 0; k < QUIET; ++k) setting_try(quiet[k].setting, own_quiet[k]);
    if (launch) stopwatch_stop(), keys_back(), steps_end();
    FILE *file = table_open("", "w");
    if (broken) line_put(file, "%s: stopped, %s", place->name, broken);
    else if (by_rounds()) rounds_print(file);
    else if (!launch) table_print(file);
    if (by_code && !broken && scene_stayed()) turn_end(file);
    if (by_code && !broken && !scene_stayed()) remark = "the scene moved, this start does not count";
    if (!broken && !by_rounds() && !launch && !scene_stayed()) line_put(file, "the scene did not stay the same, do not trust these numbers");
    line_put(file, "the saves are %s", saves_sum() == saves_before ? "as they were" : "CHANGED");
    line_put(file, "done, the settings of the player are back");
    if (file) fclose(file);
    state_set(DONE);
}

static double slow_quarter(void) {
    u32 from = long_frames * 3 / 4;
    double sum = 0;
    for (u32 k = from; k < long_frames; ++k) sum += lengths[k];
    return sum / (long_frames - from);
}

static void part_end(void) {
    Part *one = &parts[part];
    if (launch) block_end(), stopwatch_end();
    host_clocks(&one->clocks);
    one->frames = long_frames;
    one->people = measure_people();
    for (u32 k = 0; k < CLOCKS; ++k) one->values[k] = value_of(samples[k], blocks);
    qsort(lengths, long_frames, sizeof *lengths, longer);
    one->middle = lengths[long_frames / 2];
    one->worst = lengths[long_frames * 95 / 100];
    one->slow = slow_quarter();
    one->seconds = (double)(frame_since - since) / SECOND;
    u32 fast = 0;
    while (fast < long_frames && lengths[fast] < AT_LIMIT) ++fast;
    one->at_limit = 100.0 * fast / long_frames;
    ++part;
    ended = host_now();
    state_set(CHANGING);
}

static u64 measured_time(void) {
    u64 seconds = option(SET_MEASURE_SECONDS);
    if (launch && seconds * SECOND > STEP_MEASURED) return STEP_MEASURED;
    return (by_rounds() && seconds > ROUND_SECONDS ? ROUND_SECONDS : seconds) * SECOND;
}

static u64 skipped_time(u32 at) {
    if (launch) return STEP_SKIPPED;
    if (!by_rounds()) return SKIPPED;
    return SECOND * (ROUND_SKIPPED + warm_seconds(parts[at].setting, parts[at].alone));
}

static u64 parts_time(void) {
    u64 time = 0;
    for (u32 k = part; k < part_count; ++k) time += skipped_time(k) + measured_time() + TURN_TAKES;
    return time;
}

static u64 wait_time(void) { return (place->before_seconds + place->settle_seconds) * SECOND; }

static void places_plan(void) {
    const MeasurePlace *first = place;
    u32 count = 0;
    for (; place; place = place_after(place), ++count) {
        if (count == PLACES) stop("more than %d places to measure one after another", PLACES);
        place_plan(count);
        places_time[count] = wait_time() + parts_time();
    }
    for (u32 k = count - 1; k; --k) places_time[k - 1] += places_time[k];
    place = first;
}

const char *measure_progress(void) {
    static char text[128];
    State now = state_now();
    if (now == DONE && !broken) return remark ?: "done";
    if (now == DONE) return snprintf(text, sizeof text, "measuring stopped: %s", broken), text;
    u64 left = parts_time() + places_time[phase + 1] + (now == WAITING ? wait_time() : 0);
    snprintf(text, sizeof text, "%llu%%, %llu min left", 100 - 100 * left / places_time[0], (left + MINUTE - 1) / MINUTE);
    return text;
}

static void part_begin(u64 now) {
    blocks = frames = long_frames = 0;
    if (launch) stopwatch_begin();
    clocks_read(before);
    since = block_since = frame_since = now;
    state_set(MEASURING);
}

static void frame_add(u64 now) {
    if (long_frames < FRAMES) lengths[long_frames++] = (double)(now - frame_since) / 1e6;
    frame_since = now;
    ++frames;
    if (!launch && now - block_since >= SECOND) block_end();
    if (now - since >= measured_time()) part_end();
}

static void frame_skip(u64 now) {
    if (now - frame_since >= SECOND) since = now;
    frame_since = now;
    if (now - since >= skipped_time(part)) part_begin(now);
}

bool measure_event(const char *name) {
    if (!place) return true;
    if (there) return false;
    if (strcmp(name, place->event)) return true;
    there = true;
    came = since = host_now(), came_played = measure_game_time();
    stance_ask();
    say("MEASURE %s: the place is there, %u seconds to settle", place->name, place->settle_seconds);
    return true;
}

static bool picture_same(void) {
    char picture[sizeof picture_before];
    picture_line(picture, sizeof picture);
    if (!*picture_before || !strcmp(picture, picture_before)) return true;
    say("MEASURE the first part had the %s", picture_before);
    say("MEASURE now it is the %s", picture);
    return false;
}

static void place_ready(void) {
    if (launch && !picture_same()) broken = "the picture is not the one of the first part";
    if (launch) stopwatch_start();
    docked = host_docked();
    stops = host_stops();
    say("MEASURE %s: %u parts, %llu seconds, %s", place->name, part_count, parts_time() / SECOND, docked ? "docked" : "in hands");
    state_set(CHANGING);
}

static void place_wait(u64 now) {
    if (measure_game_time() - came_played < place->before_seconds * 1000) {
        since = now;
        if (now - came >= LOST) broken = "the game did not start in five minutes", state_set(CHANGING);
        return;
    }
    StanceStep step = stance_step(place->stance, now);
    if (step == STANCE_WAITS) since = now;
    if (step == STANCE_FAILED) broken = place->stance == WORLD_STANDS ? "the pause did not open" : "the pause did not close", state_set(CHANGING);
    if (step == STANCE_REACHED && now - since >= place->settle_seconds * SECOND) place_ready();
}

static void extra_work(void) {
    u64 end = host_now() + option(SET_EXTRA_WORK) * 1000;
    while (host_now() < end) {
    }
}

void measure_frame(void) {
    extra_work();
    State now_state = state_now();
    if (now_state == OFF || now_state == DONE) return;
    if (!saves_before) saves_before = saves_sum();
    u64 now = host_now();
    if (now_state == WAITING && !there && now - asked >= LOST) broken = "the place did not come in five minutes", state_set(CHANGING);
    stance_frame();
    if (now_state == WAITING && there) place_wait(now);
    if (now_state == SKIPPING) frame_skip(now);
    if (now_state == MEASURING) frame_add(now);
}

void measure_turn(void) {
    if (state_now() != CHANGING) return;
    gpu_wait_idle();
    if (launch && part > written) step_write(&parts[written]);
    if (!broken && host_docked() != docked) broken = docked ? "the console was taken from the dock" : "the console was put into the dock";
    if (!broken && stance_lost(place->stance)) broken = place->stance == WORLD_STANDS ? "the pause closed by itself" : "the game stands still";
    if (!broken && host_stops() != stops) broken = "the game was left for the HOME menu or the console slept";
    if (!broken && part == part_count && place_after(place)) return place_next();
    if (broken || part == part_count) return finish();
    if (launch) keys_apply(part);
    else part_apply(&parts[part]);
    since = frame_since = host_now();
    parts[part].turn = ended ? (double)(since - ended) / MILLION : 0;
    state_set(SKIPPING);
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

static bool table_start(void) {
    const MeasurePlace *first = place;
    bool whole = true;
    for (u32 k = 0; place; place = place_after(place), ++k) {
        keys_read(k, place->name, launch);
        whole &= steps_found() >= keys_steps();
    }
    if (whole) return say("MEASURE %s: table %s is measured, take measure and measure_table out of the settings", first->name, launch), false;
    place = first;
    return true;
}

static bool chosen_anywhere(void) {
    const char *only = option_text(SET_MEASURE_ONLY);
    if (!only || !by_rounds()) return true;
    for (const MeasurePlace *where = place; where; where = where->next ? place_of(where->next) : NULL)
        if (chosen_in(where)) return true;
    say("MEASURE %s: nothing of \"%s\" is measured here, look at the names in measure_only", place->name, only);
    place = NULL;
    return false;
}

void measure_start(void) {
    const char *name = option_text(SET_MEASURE);
    if (!name) return;
    place = place_of(name);
    if (option_text(SET_MEASURE_CODE) && !code_start(option_text(SET_MEASURE_CODE))) return;
    launch = by_code ? NULL : option_text(SET_MEASURE_TABLE);
    if ((launch && !table_start()) || !chosen_anywhere()) return;
    if (measured_setting_count > SETTINGS_KEPT) stop("more than %d settings to measure", SETTINGS_KEPT);
    for (i32 k = 0; k < (i32)measured_setting_count; ++k) {
        own[k] = option_text(measured_settings[k].setting);
        if (!is_left(k) && !is_players(k)) setting_try(measured_settings[k].setting, usual_in(k));
    }
    if (by_code) code_try();
    setting_try(SET_ARGUMENTS, place->arguments);
    setting_try(SET_INPUT, place->input);
    for (u32 k = 0; k < QUIET; ++k) {
        own_quiet[k] = option_text(quiet[k].setting);
        setting_try(quiet[k].setting, quiet[k].value);
    }
    places_plan();
    place_plan(0);
    steps_tell();
    say("MEASURE %s: waiting for the place, %llu minutes in all", place->name, (places_time[0] + MINUTE - 1) / MINUTE);
    asked = host_now();
    state_set(WAITING);
    measure_event("boot");
}
