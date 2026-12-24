#include "runtime.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { SLOTS = 4, NAME = 32, LISTED = 64, CREATE = 4, CREATE_OR_OPEN = 32, BLOCKS = 32768 };
enum {
    BAD_PARAMETER = 0x809F0000, NOT_MOUNTED = 0x809F0004, EXISTS = 0x809F0007, NOT_FOUND = 0x809F0008, INTERNAL = 0x809F000B, FULL = 0x809F000C,
    ALREADY_MOUNTED = 0x809F000D,
};
enum { DIALOG_IDLE, DIALOG_READY, DIALOG_RUNNING, DIALOG_FINISHED };
enum { DIALOG_NOT_READY = 0x80B80003, DIALOG_NOT_FINISHED = 0x80B80005, DIALOG_NOT_RUNNING = 0x80B8000B };
enum { LIST = 1, PROGRESS = 5, MESSAGE_PROGRESS = 2, CANCELLED = 1 };

typedef struct {
    char title[128], subtitle[128], detail[1024];
    u32 user;
    i32 pad;
    i64 time;
    u8 spare[32];
} SaveAbout;

typedef struct {
    i32 user, pad;
    const char *name;
    u64 blocks;
    u32 mode;
} MountRequest;

typedef struct {
    char point[16];
    u64 required;
    u32 unused, created;
    u8 spare[32];
} MountResult;

typedef struct {
    i32 user, pad;
    const char *title, *name;
} SaveNamed;

typedef struct {
    SaveNamed which;
    u32 key, order;
} SearchRequest;

typedef struct {
    u32 found;
    i32 pad;
    char (*names)[NAME];
    u32 room, filled;
    SaveAbout *abouts;
    struct {
        u64 blocks, free;
        u8 spare[32];
    } *sizes;
} SearchResult;

typedef struct {
    const void *data;
    u64 room, size;
} SaveIcon;

typedef struct {
    char name[NAME];
    SaveAbout about;
} Save;

typedef struct {
    u32 status, mode, result;
    u64 user;
    char name[NAME];
} Dialog;

_Static_assert(sizeof(SaveAbout) == 1328, "save description layout");
_Static_assert(sizeof(MountResult) == 64, "mount result layout");

static char slots[SLOTS][NAME];
static u32 guard;
static u32 sort_key, sort_order;
static Dialog save_dialog, message_dialog;

static bool named_well(const char *name) { return name && name[0] && name[0] != '.' && strnlen(name, NAME) < NAME && !strchr(name, '/'); }
static void folder_of(char *out, size_t size, const char *name, const char *rest) {
    snprintf(out, size, "%s/save/%s%s", host_user_folder(), name, rest);
}

static void about_write(const char *name, const SaveAbout *about) {
    char path[1024];
    folder_of(path, sizeof path, name, ".about");
    FILE *file = fopen(path, "wb");
    if (!file) stop("cannot write %s", path);
    SaveAbout copy = *about;
    copy.time = time(NULL);
    fwrite(&copy, sizeof copy, 1, file);
    fclose(file);
}
static SaveAbout about_read(const char *name) {
    SaveAbout about = {0};
    char path[1024];
    folder_of(path, sizeof path, name, ".about");
    FILE *file = fopen(path, "rb");
    if (file) {
        if (fread(&about, sizeof about, 1, file) != 1) about = (SaveAbout){0};
        fclose(file);
    }
    return about;
}

static i32 slot_of(const char *point) {
    if (strncmp(point, "/savedata", 9)) return -1;
    i32 slot = point[9] - '0';
    return slot >= 0 && slot < SLOTS && slots[slot][0] ? slot : -1;
}
bool save_path(const char *path, char *out, size_t size) {
    i32 slot = slot_of(path);
    if (slot < 0) return false;
    folder_of(out, size, slots[slot], path + 10);
    return true;
}

i32 IMPORT(sceSaveDataInitialize3)(const void *parameters) { return 0; }
i32 IMPORT(sceSaveDataTerminate)(void) { return 0; }

static i32 mount(const MountRequest *request, MountResult *result) {
    char path[1024];
    if (!named_well(request->name)) return (i32)BAD_PARAMETER;
    folder_of(path, sizeof path, request->name, "");
    struct stat about;
    bool exists = !stat(path, &about);
    if (exists && request->mode & CREATE) return (i32)EXISTS;
    if (!exists && !(request->mode & (CREATE | CREATE_OR_OPEN))) return (i32)NOT_FOUND;
    i32 slot = -1;
    for (i32 k = SLOTS - 1; k >= 0; --k) {
        if (!strcmp(slots[k], request->name)) return (i32)ALREADY_MOUNTED;
        if (!slots[k][0]) slot = k;
    }
    if (slot < 0) return (i32)FULL;
    if (!exists) {
        if (mkdir(path, 0755)) return (i32)INTERNAL;
        about_write(request->name, &(SaveAbout){0});
    }
    strcpy(slots[slot], request->name);
    *result = (MountResult){.created = !exists};
    snprintf(result->point, sizeof result->point, "/savedata%d", slot);
    say("save %s mounted at %s, %s", request->name, result->point, exists ? "opened" : "created");
    return 0;
}
i32 IMPORT(sceSaveDataMount2)(const MountRequest *request, MountResult *result) {
    lock_take(&guard);
    i32 answer = mount(request, result);
    lock_give(&guard);
    return answer;
}
i32 IMPORT(sceSaveDataUmount)(const char *point) {
    lock_take(&guard);
    i32 slot = slot_of(point);
    if (slot >= 0) slots[slot][0] = 0;
    lock_give(&guard);
    return slot >= 0 ? 0 : (i32)NOT_FOUND;
}
i32 IMPORT(sceSaveDataSetParam)(const char *point, u32 kind, const void *data, u64 size) {
    i32 slot = slot_of(point);
    if (slot < 0) return (i32)NOT_MOUNTED;
    SaveAbout about = about_read(slots[slot]);
    switch (kind) {
    case 0: about = *(const SaveAbout *)data; break;
    case 1: snprintf(about.title, sizeof about.title, "%.*s", (int)size, (const char *)data); break;
    case 2: snprintf(about.subtitle, sizeof about.subtitle, "%.*s", (int)size, (const char *)data); break;
    case 3: snprintf(about.detail, sizeof about.detail, "%.*s", (int)size, (const char *)data); break;
    case 4: about.user = *(const u32 *)data; break;
    default: return (i32)BAD_PARAMETER;
    }
    about_write(slots[slot], &about);
    return 0;
}
i32 IMPORT(sceSaveDataSaveIcon)(const char *point, const SaveIcon *icon) {
    i32 slot = slot_of(point);
    if (slot < 0) return (i32)NOT_MOUNTED;
    char path[1024];
    folder_of(path, sizeof path, slots[slot], ".png");
    FILE *file = fopen(path, "wb");
    if (!file) return (i32)INTERNAL;
    bool written = fwrite(icon->data, 1, icon->size, file) == icon->size;
    fclose(file);
    return written ? 0 : (i32)INTERNAL;
}
i32 IMPORT(sceSaveDataDelete)(const SaveNamed *which) {
    if (!named_well(which->name)) return (i32)BAD_PARAMETER;
    char from[1024], to[1024], stamp[64];
    snprintf(stamp, sizeof stamp, ".deleted-%lld", (long long)time(NULL));
    folder_of(from, sizeof from, which->name, "");
    snprintf(to, sizeof to, "%s/temp/%s%s", host_user_folder(), which->name, stamp);
    if (rename(from, to)) return (i32)NOT_FOUND;
    say("save %s moved to %s", which->name, to);
    return 0;
}

static bool matches(const char *text, const char *pattern) {
    if (!*pattern) return !*text;
    if (*pattern == '%') {
        for (;; ++text) {
            if (matches(text, pattern + 1)) return true;
            if (!*text) return false;
        }
    }
    return *text && (*pattern == '_' || *pattern == *text) && matches(text + 1, pattern + 1);
}
static int in_order(const void *left, const void *right) {
    const Save *a = left, *b = right;
    int order = sort_key == 1   ? (a->about.user > b->about.user) - (a->about.user < b->about.user)
                : sort_key == 3 ? (a->about.time > b->about.time) - (a->about.time < b->about.time)
                                : strcmp(a->name, b->name);
    return sort_order ? -order : order;
}
i32 IMPORT(sceSaveDataDirNameSearch)(const SearchRequest *request, SearchResult *result) {
    char path[1024];
    folder_of(path, sizeof path, "", "");
    lock_take(&guard);
    Save *saves = malloc(LISTED * sizeof *saves);
    u32 count = 0;
    DIR *folder = opendir(path);
    if (!folder) stop("no save folder %s", path);
    for (struct dirent *entry; count < LISTED && (entry = readdir(folder));) {
        if (!named_well(entry->d_name) || strchr(entry->d_name, '.')) continue;
        if (request->which.name && request->which.name[0] && !matches(entry->d_name, request->which.name)) continue;
        strcpy(saves[count].name, entry->d_name);
        saves[count++].about = about_read(entry->d_name);
    }
    closedir(folder);
    sort_key = request->key;
    sort_order = request->order;
    qsort(saves, count, sizeof *saves, in_order);
    result->found = count;
    result->filled = count < result->room ? count : result->room;
    for (u32 k = 0; k < result->filled; ++k) {
        if (result->names) memcpy(result->names[k], saves[k].name, NAME);
        if (result->abouts) result->abouts[k] = saves[k].about;
        if (result->sizes) {
            memset(&result->sizes[k], 0, sizeof *result->sizes);
            result->sizes[k].blocks = BLOCKS;
            result->sizes[k].free = BLOCKS / 2;
        }
    }
    free(saves);
    lock_give(&guard);
    return 0;
}

static i32 dialog_start(Dialog *dialog) { return dialog->status = DIALOG_READY, 0; }
static i32 dialog_end(Dialog *dialog) { return dialog->status = DIALOG_IDLE, 0; }
static i32 dialog_close(Dialog *dialog) {
    if (dialog->status != DIALOG_RUNNING) return (i32)DIALOG_NOT_RUNNING;
    return dialog->status = DIALOG_FINISHED, 0;
}
static i32 dialog_progress(Dialog *dialog) { return dialog->status == DIALOG_RUNNING ? 0 : (i32)DIALOG_NOT_RUNNING; }

i32 IMPORT(sceSaveDataDialogInitialize)(void) { return dialog_start(&save_dialog); }
i32 IMPORT(sceSaveDataDialogTerminate)(void) { return dialog_end(&save_dialog); }
i32 IMPORT(sceSaveDataDialogUpdateStatus)(void) { return (i32)save_dialog.status; }
i32 IMPORT(sceSaveDataDialogIsReadyToDisplay)(void) { return 1; }
i32 IMPORT(sceSaveDataDialogClose)(const void *parameters) { return dialog_close(&save_dialog); }
i32 IMPORT(sceSaveDataDialogProgressBarSetValue)(i32 target, u32 value) { return dialog_progress(&save_dialog); }
i32 IMPORT(sceSaveDataDialogOpen)(const u8 *request) {
    if (save_dialog.status == DIALOG_IDLE) return (i32)DIALOG_NOT_READY;
    const u8 *items = *(const u8 *const *)(request + 72);
    const char *names = items ? *(const char *const *)(items + 16) : NULL;
    u32 count = items ? *(const u32 *)(items + 24) : 0;
    save_dialog = (Dialog){.mode = *(const u32 *)(request + 52), .user = *(const u64 *)(request + 112)};
    save_dialog.status = save_dialog.mode == PROGRESS ? DIALOG_RUNNING : DIALOG_FINISHED;
    if (count) memcpy(save_dialog.name, names, NAME - 1);
    if (save_dialog.mode == LIST && !count && !*(const u64 *)(items + 32)) save_dialog.result = CANCELLED;
    say("save dialog: mode %u, %u saves, first %s, answered %s", save_dialog.mode, count, count ? save_dialog.name : "none", save_dialog.result ? "cancel" : "yes");
    return 0;
}
i32 IMPORT(sceSaveDataDialogGetResult)(u8 *out) {
    if (save_dialog.status != DIALOG_FINISHED) return (i32)DIALOG_NOT_FINISHED;
    *(u32 *)out = save_dialog.mode;
    *(u32 *)(out + 4) = save_dialog.result;
    *(u32 *)(out + 8) = 1;
    char *name = *(char **)(out + 16);
    SaveAbout *about = *(SaveAbout **)(out + 24);
    if (name) memcpy(name, save_dialog.name, NAME);
    if (about && save_dialog.name[0]) *about = about_read(save_dialog.name);
    *(u64 *)(out + 32) = save_dialog.user;
    return 0;
}

i32 IMPORT(sceCommonDialogInitialize)(void) { return 0; }
i32 IMPORT(sceMsgDialogInitialize)(void) { return dialog_start(&message_dialog); }
i32 IMPORT(sceMsgDialogTerminate)(void) { return dialog_end(&message_dialog); }
i32 IMPORT(sceMsgDialogUpdateStatus)(void) { return (i32)message_dialog.status; }
i32 IMPORT(sceMsgDialogClose)(void) { return dialog_close(&message_dialog); }
i32 IMPORT(sceMsgDialogOpen)(const u8 *request) {
    if (message_dialog.status == DIALOG_IDLE) return (i32)DIALOG_NOT_READY;
    message_dialog.mode = *(const u32 *)(request + 56);
    message_dialog.status = message_dialog.mode == MESSAGE_PROGRESS ? DIALOG_RUNNING : DIALOG_FINISHED;
    say("message dialog: mode %u, answered yes", message_dialog.mode);
    return 0;
}
i32 IMPORT(sceMsgDialogGetResult)(u32 *out) {
    if (message_dialog.status != DIALOG_FINISHED) return (i32)DIALOG_NOT_FINISHED;
    out[0] = message_dialog.mode;
    out[1] = 0;
    out[2] = 1;
    return 0;
}
