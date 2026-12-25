#include "heard.h"

#include <stdlib.h>
#include <string.h>

enum { ROWS = 4096, PRINTED = 32 };

static Heard *rows[ROWS], *newest, *oldest;
static u64 room_used, pieces_found, pieces_missed, found_work, missed_work;

static u64 room_of(u32 size, u32 sound_size) { return sizeof(Heard) + 2 * (u64)size + sound_size; }
static Heard **row_of(u64 print) { return &rows[print >> 52]; }

static u64 mix(u64 print, const u8 *data) {
    u64 words[4];
    memcpy(words, data, sizeof words);
    for (u32 k = 0; k < 4; ++k) print = (print ^ words[k]) * 0x9E3779B97F4A7C15ull, print ^= print >> 29;
    return print;
}

static u64 print_of(const HeardKey *key) {
    u64 print = (u64)key->config << 32 | key->size;
    if (key->size < PRINTED) return print;
    if (key->before) print = mix(~print, key->before + key->size - PRINTED);
    return mix(mix(print, key->now), key->now + key->size - PRINTED) * 0xD6E8FEB86659FD93ull;
}

static bool same(const Heard *heard, const HeardKey *key) {
    if (heard->size != key->size || heard->config != key->config || heard->fresh != !key->before) return false;
    return (heard->fresh || !memcmp(heard->data, key->before, key->size)) && !memcmp(heard->data + key->size, key->now, key->size);
}

static void unlink_age(Heard *heard) {
    *(heard->newer ? &heard->newer->older : &newest) = heard->older;
    *(heard->older ? &heard->older->newer : &oldest) = heard->newer;
}

static void link_newest(Heard *heard) {
    heard->newer = NULL;
    heard->older = newest;
    *(newest ? &newest->newer : &oldest) = heard;
    newest = heard;
}

static void take_out(Heard *heard) {
    Heard **at = row_of(heard->print);
    while (*at != heard) at = &(*at)->next;
    *at = heard->next;
    unlink_age(heard);
    room_used -= room_of(heard->size, heard->sound_size);
}

static Heard *room_take(u64 room, u64 most) {
    Heard *found = NULL;
    for (Heard *heard = oldest, *newer; heard && room_used + room > most; heard = newer) {
        newer = heard->newer;
        if (heard->users) continue;
        take_out(heard);
        if (!found && room_of(heard->size, heard->sound_size) == room) found = heard;
        else free(heard);
    }
    return found ? found : malloc(room);
}

Heard *heard_find(const HeardKey *key) {
    if (!option(SET_SOUND_KEPT_MB)) return NULL;
    u64 print = print_of(key);
    for (Heard *heard = *row_of(print); heard; heard = heard->next) {
        if (heard->print != print || !same(heard, key)) continue;
        unlink_age(heard);
        link_newest(heard);
        ++heard->users;
        ++pieces_found;
        found_work += heard->sound_size;
        return heard;
    }
    return NULL;
}

Heard *heard_new(const HeardKey *key, u32 sound_size) {
    u64 room = room_of(key->size, sound_size), most = option(SET_SOUND_KEPT_MB) << 20;
    if (room > most) return NULL;
    ++pieces_missed;
    missed_work += sound_size;
    Heard *heard = room_take(room, most);
    *heard = (Heard){.print = print_of(key), .size = key->size, .sound_size = sound_size, .config = key->config, .fresh = !key->before};
    if (key->before) memcpy(heard->data, key->before, key->size);
    memcpy(heard->data + key->size, key->now, key->size);
    return heard;
}

void heard_keep(Heard *heard) {
    heard->next = *row_of(heard->print);
    *row_of(heard->print) = heard;
    link_newest(heard);
    room_used += room_of(heard->size, heard->sound_size);
}

void heard_leave(Heard *heard) { --heard->users; }

void heard_print(void) {
    static u64 before_found, before_missed;
    u64 again = found_work, fresh = missed_work, part = again - before_found, all = part + fresh - before_missed;
    if (!all) return;
    say("sound kept: %llu pieces asked for, %llu found, %llu%% of the work since the last line; %.1f MB kept", pieces_found + pieces_missed, pieces_found, part * 100 / all, (double)room_used / 1048576);
    before_found = again, before_missed = fresh;
}
