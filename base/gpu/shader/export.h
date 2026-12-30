#pragma once

#include <stdio.h>
#include <string>
#include <sys/stat.h>
#include <unordered_map>

#include "catalog.h"
#include "profile.h"
#include "record.h"

extern const u64 export_pause;

namespace {

std::unordered_map<u64, std::vector<gcn_shader *>> exported;
std::unordered_map<u64, u32> refused;

std::vector<u8> reads;

bool recorded_read(void *context, u64 at, void *out, u64 size) {
    if (!guest_read(context, at, out, size)) return false;
    RecordRead head = {at, size};
    reads.insert(reads.end(), (const u8 *)&head, (const u8 *)(&head + 1));
    reads.insert(reads.end(), (const u8 *)out, (const u8 *)out + size);
    return true;
}

u64 sum_of_record(const RecordHead &head) { return catalog_mix_all(catalog_mix_runtime(0xCBF29CE484222325ull, &head.runtime), reads.data(), reads.size()); }

void save(const RecordHead &head, u64 whole) {
    std::string folder = std::string(host_user_folder()) + "/export";
    mkdir(folder.c_str(), 0755);
    char name[96];
    snprintf(name, sizeof name, "/%016llx_%016llx_%u_%016llx.rec", head.hash, whole, head.stage, sum_of_record(head));
    FILE *file = fopen((folder + name).c_str(), "wb");
    fwrite(&head, 1, sizeof head, file);
    fwrite(reads.data(), 1, reads.size(), file);
    fclose(file);
}

}

void shader_export(const GpuState *state, gcn_hw_stage stage, const CatalogName &name, u64 code, const u32 *user) {
    static u64 allowed;
    if (host_now() < allowed) return;
    static const gcn_profile profile = profile_switch();
    std::vector<gcn_shader *> &list = exported[name.whole];
    gcn_runtime_info runtime;
    gcn_sw_stage logical = catalog_stage(stage);
    gcn_runtime_info_from_regs(state->registers, REGISTERS, stage, logical, &profile, &runtime);
    if (gcn_shader_find_compatible(list.data(), (u32)list.size(), user, &runtime, guest_read, nullptr) >= 0) return;
    if (refused[name.whole] > 4) return;
    gcn_compile_desc about = {};
    about.hw_stage = stage;
    about.sw_stage = logical;
    about.code_addr = code;
    memcpy(about.user_data, user, sizeof about.user_data);
    about.runtime = &runtime;
    about.profile = &profile;
    about.read_guest = recorded_read;
    reads.clear();
    about.pool = list.data();
    about.pool_count = (u32)list.size();
    char problem[512] = "";
    gcn_shader *made = nullptr;
    gcn_status result = gcn_compile(&about, &made, problem, sizeof problem);
    allowed = host_now() + export_pause;
    if (result != GCN_OK) {
        say("export: shader %016llx, stage %u: %s", name.name, stage, problem);
        if (made) gcn_shader_destroy(made);
        ++refused[name.whole];
        return;
    }
    RecordHead head = {RECORD_MARK, stage, name.name, code};
    memcpy(head.user, user, sizeof head.user);
    head.runtime = runtime;
    save(head, name.whole);
    list.push_back(made);
}
