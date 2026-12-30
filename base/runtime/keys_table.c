#include "keys_table.h"

#include <stdlib.h>
#include <string.h>

enum { TABLES = 2, COLUMNS = 64, STEPS = 320, JOINED = 4, LINE = 4096, PATH = 1024, VALUE = 16 };

typedef struct {
    char name[96], on[VALUE], off[VALUE];
    Setting keys[JOINED];
    u32 count;
} Column;

typedef struct {
    char path[PATH];
    Column columns[COLUMNS];
    u64 steps[STEPS];
    u32 column_count, step_count;
} Table;

static const char EMPTY[] = "EMPTY_";

static Table tables[TABLES], *table = tables;
static struct {
    const char *value;
    bool kept;
} own[SETTING_COUNT];

static Setting key_named(const char *name) {
    for (Setting key = 0; key < SETTING_COUNT; ++key)
        if (!strcmp(setting_name(key), name)) return key;
    stop("measure_table: %s asks for %s, this build has no such setting", table->path, name);
}

static void values_read(Column *column, char *values) {
    char *off = values ? strchr(values, ':') : NULL;
    if (off) *off++ = 0;
    snprintf(column->on, sizeof column->on, "%s", values ? values : "1");
    snprintf(column->off, sizeof column->off, "%s", off ? off : "0");
}

static void key_add(Column *column, const char *name) {
    if (column->count == JOINED) stop("measure_table: %s has more than %d keys in one column", table->path, JOINED);
    Setting key = key_named(name);
    column->keys[column->count++] = key;
    if (!own[key].kept) own[key].value = option_text(key), own[key].kept = true;
}

static void column_add(char *name) {
    if (table->column_count == COLUMNS) stop("measure_table: %s has more than %d columns", table->path, COLUMNS);
    Column *column = &table->columns[table->column_count++];
    *column = (Column){0};
    snprintf(column->name, sizeof column->name, "%s", name);
    if (!strncmp(name, EMPTY, sizeof EMPTY - 1)) return;
    char *values = strchr(name, '='), *rest;
    if (values) *values++ = 0;
    values_read(column, values);
    for (char *key = strtok_r(name, "+", &rest); key; key = strtok_r(NULL, "+", &rest)) key_add(column, key);
}

static void step_add(const char *line) {
    size_t count = strspn(line, "01");
    if (count != table->column_count) stop("measure_table: step %u of %s has %zu columns, its first line %u", table->step_count + 1, table->path, count, table->column_count);
    if (table->step_count == STEPS) stop("measure_table: %s has more than %d steps", table->path, STEPS);
    u64 step = 0;
    for (u32 k = 0; k < count; ++k) step |= (u64)(line[k] == '1') << k;
    table->steps[table->step_count++] = step;
}

static void lines_read(FILE *file) {
    char line[LINE], *rest;
    if (!fgets(line, sizeof line, file)) stop("measure_table: %s is empty", table->path);
    for (char *name = strtok_r(line, " \r\n", &rest); name; name = strtok_r(NULL, " \r\n", &rest)) column_add(name);
    while (fgets(line, sizeof line, file))
        if (strspn(line, " \r\n") != strlen(line)) step_add(line);
    if (!table->step_count) stop("measure_table: %s has no steps", table->path);
}

void keys_read(u32 which, const char *place, const char *launch) {
    keys_choose(which);
    snprintf(table->path, sizeof table->path, "%s", host_settings_file());
    char *name = strrchr(table->path, '/') + 1;
    snprintf(name, sizeof table->path - (size_t)(name - table->path), "keys/%s-%s.txt", place, launch);
    FILE *file = fopen(table->path, "r");
    if (!file) stop("measure_table: there is no table %s", table->path);
    lines_read(file);
    fclose(file);
}

void keys_choose(u32 which) { table = &tables[which]; }
u32 keys_steps(void) { return table->step_count; }

void keys_apply(u32 step) {
    for (u32 k = 0; k < table->column_count; ++k) {
        const Column *column = &table->columns[k];
        for (u32 n = 0; n < column->count; ++n) setting_try(column->keys[n], table->steps[step] >> k & 1 ? column->on : column->off);
    }
}

void keys_back(void) {
    for (Setting key = 0; key < SETTING_COUNT; ++key)
        if (own[key].kept) setting_try(key, own[key].value);
}

bool keys_named(const char *names) {
    for (u32 k = 0; k < table->column_count; ++k) {
        size_t size = strlen(table->columns[k].name);
        if (strncmp(names, table->columns[k].name, size) || !strchr(" \r\n", names[size])) return false;
        names += size + 1;
    }
    return true;
}

static void value_add(char *out, size_t size, Setting key) {
    size_t used = strlen(out);
    snprintf(out + used, size - used, " %s=%s", setting_name(key), option_text(key) ?: "");
}

void picture_line(char *out, size_t size) {
    snprintf(out, size, "picture");
    for (Setting key = 0; key < SETTING_COUNT; ++key)
        if (setting_of_picture(key) && key != SET_FRAME_LIMIT) value_add(out, size, key);
    for (u32 k = 0; k < setting_group_count; ++k)
        for (u32 n = 0; n < setting_groups[k].count; ++n) value_add(out, size, setting_groups[k].parts[n]);
}

void keys_names_write(FILE *file) {
    for (u32 k = 0; k < table->column_count; ++k) fprintf(file, " %s", table->columns[k].name);
    fprintf(file, "\n");
}

void keys_step_write(FILE *file, u32 step) {
    char bits[COLUMNS + 1] = "";
    for (u32 k = 0; k < table->column_count; ++k) bits[k] = table->steps[step] >> k & 1 ? '1' : '0';
    fprintf(file, "step=%u bits=%s", step + 1, bits);
}
