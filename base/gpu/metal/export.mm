#include "metal.h"

#include <stdio.h>
#include <string>
#include <sys/stat.h>
#include <unordered_map>

#include "../shader/catalog.h"
#include "../shader/profile.h"
#include "../shader/record.h"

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

void save(size_t number, const RecordHead &head) {
    std::string folder = std::string(host_user_folder()) + "/export";
    mkdir(folder.c_str(), 0755);
    char name[64];
    snprintf(name, sizeof name, "/%016llx_%u_%03zu.rec", head.hash, head.stage, number);
    FILE *file = fopen((folder + name).c_str(), "wb");
    fwrite(&head, 1, sizeof head, file);
    fwrite(reads.data(), 1, reads.size(), file);
    fclose(file);
}

}

void shader_export(const GpuState *state, gcn_hw_stage stage, u64 code, const u32 *user) {
    static const bool wanted = option("EXPORT_SHADERS", 0);
    static const gcn_profile profile = profile_switch();
    if (!wanted) return;
    u64 hash = catalog_hash(code, guest_present);
    std::vector<gcn_shader *> &list = exported[hash];
    gcn_runtime_info runtime;
    gcn_sw_stage logical = catalog_stage(stage);
    gcn_runtime_info_from_regs(state->registers, REGISTERS, stage, logical, &profile, &runtime);
    if (gcn_shader_find_compatible(list.data(), (u32)list.size(), user, &runtime, guest_read, nullptr) >= 0) return;
    if (refused[hash] > 4) return;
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
    if (gcn_compile(&about, &made, problem, sizeof problem) != GCN_OK) {
        say("export: shader %016llx, stage %u: %s", hash, stage, problem);
        if (made) gcn_shader_destroy(made);
        ++refused[hash];
        return;
    }
    RecordHead head = {RECORD_MARK, stage, hash, code};
    memcpy(head.user, user, sizeof head.user);
    head.runtime = runtime;
    save(list.size(), head);
    list.push_back(made);
}
