#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum { LOADING_SCREEN = 0x1519A70, SCREEN_SHOWN = 1, SCREEN_WAITS = 2, BUILD_AT = 0x40, BUILD_SIZE = 32, STACK = 64 << 10, PIECE = 256 << 10, KEPT = 3, PATH = 1024 };

static const u64 SECOND = 1000000000, LOOK = SECOND / 10, ASKED_EVERY = 2 * SECOND, WRITTEN_EVERY = 60 * SECOND;

typedef struct {
    char mark[8];
    u8 build[BUILD_SIZE];
    u64 size, frames, seconds;
} CountsHead;

#if HOST_MAC
extern u8 counts_begin[] __asm__("section$start$__DATA$__llvm_prf_cnts"), counts_end[] __asm__("section$end$__DATA$__llvm_prf_cnts");
static const u8 program[BUILD_AT + BUILD_SIZE];
#else
extern u8 counts_begin[] __asm__("__start___llvm_prf_cnts"), counts_end[] __asm__("__stop___llvm_prf_cnts");
extern const u8 program[] __asm__("_start");
#endif

static char folder[900], asking[PATH];

void host_exit_hold(void);
bool host_exit_asked(void);
void host_exit_let(void);

int __llvm_profile_runtime;

static bool behind_screen(void) {
    u32 state = *(const u32p *)(game_image() + LOADING_SCREEN);
    return state == SCREEN_SHOWN || state == SCREEN_WAITS;
}

static bool there(const char *path) {
    struct stat about;
    return !stat(path, &about);
}

static u32 session_new(void) {
    char path[PATH];
    u32 session = 1;
    snprintf(folder, sizeof folder, "%s/counts", host_user_folder());
    snprintf(asking, sizeof asking, "%s/ask", folder);
    mkdir(folder, 0777);
    remove(asking);
    while (snprintf(path, sizeof path, "%s/session-%03u", folder, session), there(path)) ++session;
    mkdir(path, 0777);
    return session;
}

static bool pieces_write(FILE *file, const u8 *from, u64 size) {
    static u8 piece[PIECE];
    for (u64 at = 0; at < size; at += PIECE) {
        u64 length = size - at < PIECE ? size - at : PIECE;
        memcpy(piece, from + at, length);
        if (fwrite(piece, 1, length, file) != length) return false;
    }
    return true;
}

static bool counts_write(u32 session, u32 number, u64 played) {
    char part[PATH], path[PATH], old[PATH];
    u64 began = host_now(), size = (u64)(counts_end - counts_begin);
    CountsHead head = {.size = size, .frames = video_flips(), .seconds = played / SECOND};
    memcpy(head.mark, "COUNTS01", sizeof head.mark);
    memcpy(head.build, program + BUILD_AT, sizeof head.build);
    snprintf(part, sizeof part, "%s/session-%03u/writing", folder, session);
    snprintf(path, sizeof path, "%s/session-%03u/%03u.counts", folder, session, number);
    FILE *file = fopen(part, "wb");
    bool whole = file && fwrite(&head, 1, sizeof head, file) == sizeof head && pieces_write(file, counts_begin, size);
    if (file) whole &= !fclose(file);
    if (!whole || rename(part, path)) return say("counts: the card did not take %s", path), false;
    if (number > KEPT) snprintf(old, sizeof old, "%s/session-%03u/%03u.counts", folder, session, number - KEPT), remove(old);
    say("counts: %s, %llu KB, %llu seconds of play, %llu ms", path, size >> 10, head.seconds, (host_now() - began) / 1000000);
    return true;
}

static bool asked(void) {
    static u64 looked;
    if (host_now() - looked < ASKED_EVERY) return false;
    looked = host_now();
    return there(asking);
}

static void count(void *unused) {
    u64 size = (u64)(counts_end - counts_begin), played = 0, written = 0;
    u8 *kept = calloc(1, size);
    u32 session = session_new(), number = 0, stops = host_stops();
    bool loading = true, focused = true;
    host_exit_hold();
    say("counts: session %u, %llu KB of counters", session, size >> 10);
    for (;;) {
        host_sleep(LOOK);
        bool loads = behind_screen();
        if (loads && !loading) memcpy(kept, counts_begin, size);
        if (!loads && loading) memcpy(counts_begin, kept, size);
        if (!loads && !loading) played += LOOK;
        loading = loads;
        bool looks = host_focused(), leaves = host_exit_asked() || (focused && !looks) || host_stops() != stops, wanted = !loads && asked();
        focused = looks, stops = host_stops();
        if (!loads && (wanted || (leaves && played > written) || played - written >= WRITTEN_EVERY)) {
            written = played;
            if (counts_write(session, ++number, played) && wanted) remove(asking);
        }
        if (host_exit_asked()) return host_exit_let();
    }
}

void count_start(void) {
    static u32 started;
    if (!__atomic_exchange_n(&started, 1, __ATOMIC_RELAXED)) host_thread_start(count, NULL, STACK, "counts", HOST_PRIORITY_WORKER, HOST_ANY_CORE);
}
