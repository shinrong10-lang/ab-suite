// BYTE Engineering — Monster Hunter Outlanders (UE5.5 ARM64) Auto-Offset Updater v1.0
// Strictly 100% READ-ONLY (Zero Memory Writes, Zero .text Patches).
// Resolves ALL UE5.5 RVAs, FField reflection layout, Camera POV, Local/Monster component offsets,
// and EArashiAttribute enum indices dynamically so future game updates auto-heal into .dc_m_off.dat!

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <elf.h>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include "byte_mem_client.hpp"
#include "mho_offsets.hpp"

namespace {

class DualLog {
public:
    bool Open(const std::string& path) {
        if (path.empty()) return false;
        fp_ = std::fopen(path.c_str(), "wb");
        return fp_ != nullptr;
    }
    ~DualLog() { if (fp_) std::fclose(fp_); }

    void Printf(const char* fmt, ...) {
        char buf[4096];
        va_list ap;
        va_start(ap, fmt);
        int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        if (n <= 0) return;
        const size_t len = std::min<size_t>(static_cast<size_t>(n), sizeof(buf) - 1U);
        std::fwrite(buf, 1, len, stdout);
        if (fp_) std::fwrite(buf, 1, len, fp_);
        std::fflush(stdout);
        if (fp_) std::fflush(fp_);
    }

private:
    FILE* fp_ = nullptr;
};

struct FieldVal {
    uint64_t val = 0;
    bool verified = false;
    std::string note;
};

struct ReflectedProp {
    std::string name;
    std::string type;
    std::string owner_cls;
    uint32_t offset = 0;
    uint8_t byte_mask = 0xFFU;
};

struct DiscoveredMhoOffsets {
    std::string pkg = "com.garena.game.mho";
    std::string game_ver = "unknown";
    std::string ver_code = "0";
    std::string map_name = "unknown";
    std::string timestamp;

    FieldVal rva_fname_cur    { mho::kRvaFNamePoolCurBlock, false, "FNamePool.CurrentBlock" };
    FieldVal rva_fname_blocks { mho::kRvaFNamePoolBlocks,   false, "FNamePool.Blocks[0]" };
    FieldVal rva_guobj        { mho::kRvaGUObjectArrayObjs, false, "TUObjectArray::Objects" };
    FieldVal rva_gworld       { mho::kRvaGWorld,            false, "UWorld*" };

    uint32_t fname_hdr = mho::kFNameHeaderBytes;
    uint32_t fname_shift = mho::kFNameLenShift;
    uint32_t fname_stride = mho::kFNameStride;
    uint8_t  fname_xor = mho::kFNameXorKey;
    uint32_t uobj_chunk_sz = mho::kUObjectChunkSize;
    uint32_t uobj_stride = mho::kUObjectItemStride;

    FieldVal uobj_cls   { mho::kUObjectClassPrivate, false, "UObject::ClassPrivate" };
    FieldVal uobj_outer { mho::kUObjectOuterPrivate, false, "UObject::OuterPrivate" };
    FieldVal uobj_name  { mho::kUObjectNamePrivate,  false, "UObject::NamePrivate" };

    uint32_t ref_super = static_cast<uint32_t>(mho::kUStructSuperStruct);
    uint32_t ref_child_props = static_cast<uint32_t>(mho::kUStructChildProperties);
    uint32_t ref_ff_class = mho::kFFieldClass;
    uint32_t ref_ff_cls_name = 0U;
    uint32_t ref_ff_next = mho::kFFieldNext;
    uint32_t ref_ff_name = mho::kFFieldName;
    uint32_t ref_fp_offset = mho::kFPropOffset;
    uint32_t ref_fp_bool_mask = mho::kFBoolByteMask;

    FieldVal world_persistent_lvl { mho::kWorldPersistentLevel,  false, "UWorld::PersistentLevel" };
    FieldVal world_levels         { mho::kWorldLevels,           false, "UWorld::Levels" };
    FieldVal world_game_state     { mho::kWorldGameState,        false, "UWorld::GameState" };
    FieldVal world_owning_gi      { mho::kWorldOwningGameInst,   false, "UWorld::OwningGameInstance" };
    FieldVal level_actors         { mho::kLevelActorsArray,      false, "ULevel::Actors" };
    FieldVal gi_local_players     { mho::kGameInstLocalPlayers,  false, "UGameInstance::LocalPlayers" };
    FieldVal lp_player_controller { mho::kLocalPlayerController, false, "ULocalPlayer::PlayerController" };
    FieldVal pc_ack_pawn          { mho::kControllerAckPawn,     false, "APlayerController::AcknowledgedPawn" };
    FieldVal pc_cam_mgr           { mho::kControllerCamManager,  false, "APlayerController::PlayerCameraManager" };
    FieldVal pc_player_state      { mho::kControllerPlayerState, false, "AController::PlayerState" };
    FieldVal cam_pov_primary      { mho::kCamMgrPovPrimary,      false, "PlayerCameraManager::CameraCachePrivate.POV" };
    FieldVal cam_pov_fallback     { mho::kCamMgrPovFallback,     false, "PlayerCameraManager::ViewTarget.POV" };
    FieldVal pov_fov_off          { mho::kPovFovOff,             false, "FMinimalViewInfo::FOV" };
    uint32_t lwc_double           = mho::kLwcIsDouble;

    FieldVal actor_time_dilation  { mho::kActorTimeDilation,     false, "AActor::CustomTimeDilation" };
    FieldVal actor_root_comp      { mho::kActorRootComponent,    false, "AActor::RootComponent" };
    FieldVal scene_rel_loc        { mho::kSceneRelLocation,      false, "USceneComponent::RelativeLocation" };
    FieldVal scene_rel_rot        { mho::kSceneRelRotation,      false, "USceneComponent::RelativeRotation" };
    FieldVal char_mesh            { mho::kCharacterMesh,         false, "ACharacter::Mesh" };
    FieldVal mesh_bone_array      { mho::kMeshBoneArray,         false, "USkinnedMeshComponent::BoneArray" };

    FieldVal char_attr_comp       { mho::kCharAttrComp,          false, "MHTsCharacter_C::AttributeComponent" };
    FieldVal char_survival_comp   { mho::kCharSurvivalComp,      false, "BP_MHCharacter_C::MHPlayerSurvivalStateComponent" };
    FieldVal survival_max_weight  { mho::kSurvivalMaxWeight,     false, "MHPlayerSurvivalStateComponent::MaxWeight" };
    FieldVal survival_curr_weight { mho::kSurvivalCurrWeight,    false, "MHPlayerSurvivalStateComponent::CurrWeight" };

    FieldVal mon_id_native        { mho::kMonsterIdNative,       false, "MHMonsterBase::MonsterIDNative" };
    FieldVal mon_is_boss          { mho::kMonsterIsBoss,         false, "MHMonsterBase::IsBossMonsterNative" };
    FieldVal mon_is_small         { mho::kMonsterIsSmall,        false, "MHMonster_C::bSmallMonster" };
    FieldVal mon_attr_comp        { mho::kMonsterAttrComp,       false, "MHMonster_C::MHMonsterAttributeComponent" };
    FieldVal mon_break_comp       { mho::kMonsterBreakPartComp,  false, "MHMonster_C::MonsterBreakablePartComponent" };
    FieldVal break_bonus          { mho::kBreakPartBonus,        false, "MonsterBreakablePartComponent::BreakableBonus" };
    FieldVal mon_state_view       { mho::kMonsterStateViewComp,  false, "MHMonster_C::MHMonsterStateViewComponent" };
    FieldVal state_broken_parts   { mho::kStateViewBrokenParts,  false, "MHMonsterStateViewComponent::BrokenPartDatas" };
    FieldVal mon_adl_comp         { mho::kMonsterAdlComp,        false, "MHMonster_C::BP_ADLStateMachineComponent" };
    FieldVal adl_move_mult        { mho::kAdlMoveSpeedMult,      false, "BP_ADLStateMachineComponent::MoveSpeedMultipy" };
    FieldVal mon_atk_speed        { mho::kMonsterAttackSpeed,    false, "MHMonster_C::CurAttackSpeed" };

    FieldVal attr_collection_off  { mho::kAttrCollectionOff,     false, "MHAttributeComponent::AttributeCollection" };

    // Dynamic EArashiAttribute indices
    uint32_t idx_attack = mho::kAttrIdxAttack;
    uint32_t idx_defence = mho::kAttrIdxDefence;
    uint32_t idx_max_health = mho::kAttrIdxMaxHealth;
    uint32_t idx_affinity_rate = mho::kAttrIdxAffinityRate;
    uint32_t idx_affinity_dmg = mho::kAttrIdxAffinityDamage;
    uint32_t idx_bonus_dmg = mho::kAttrIdxBonusDamage;
    uint32_t idx_phys_dmg_pct = mho::kAttrIdxPhysDmgPct;
    uint32_t idx_dmg_pct = mho::kAttrIdxDmgPct;
    uint32_t idx_dmg_res_pct = mho::kAttrIdxDmgResPct;
    uint32_t idx_stamina_max = mho::kAttrIdxStaminaMax;
    uint32_t idx_health = mho::kAttrIdxHealth;
    uint32_t idx_combine_en = mho::kAttrIdxCombineEnergy;
    uint32_t idx_combine_max = mho::kAttrIdxCombineEnergyMax;
    uint32_t idx_bow_en = mho::kAttrIdxBowEnergy;
    uint32_t idx_hbg_bullet = mho::kAttrIdxHbgBulletNum;
    uint32_t idx_stamina = mho::kAttrIdxStamina;
    uint32_t idx_satiation_max = mho::kAttrIdxSatiationMax;
    uint32_t idx_satiation = mho::kAttrIdxSatiation;
    uint32_t idx_pet_stamina = mho::kAttrIdxPetStamina;
    uint32_t idx_glider_en = mho::kAttrIdxGliderEnergy;
    uint32_t idx_glider_max = mho::kAttrIdxGliderEnergyMax;
    uint32_t idx_cur_rage = mho::kAttrIdxCurRage;
    uint32_t idx_max_rage = mho::kAttrIdxMaxRage;
    uint32_t idx_cur_mon_stam = mho::kAttrIdxCurMonStamina;
    uint32_t idx_max_mon_stam = mho::kAttrIdxMaxMonStamina;
    uint32_t idx_phys_dmg_ratio = mho::kAttrIdxPhysDmgRatio;

    bool live_uworld_found = false;
    bool refl_ok = false;
    bool enum_ok = false;
};

static std::string CurrentTimestampUtc() {
    const std::time_t now = std::time(nullptr);
    struct tm tm_buf{};
    gmtime_r(&now, &tm_buf);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tm_buf);
    return std::string(buf);
}

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
}

static inline bool IsHeapPtr(uint64_t raw, uint64_t mod_base, uint64_t mod_end) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL &&
           !(u >= mod_base && u < mod_end);
}

static inline bool IsModPtr(uint64_t raw, uint64_t mod_base, uint64_t mod_end) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= mod_base && u < mod_end && (u & 0x7ULL) == 0ULL;
}

static bool ContainsBytes(const uint8_t* hay, size_t hay_len, const char* needle, size_t* out_pos = nullptr) {
    const size_t nlen = std::strlen(needle);
    if (nlen == 0 || hay_len < nlen) return false;
    for (size_t i = 0; i + nlen <= hay_len; ++i) {
        if (std::memcmp(hay + i, needle, nlen) == 0) {
            if (out_pos) *out_pos = i;
            return true;
        }
    }
    return false;
}

struct MapSegment {
    uint64_t start = 0, end = 0, file_off = 0;
    std::string perms, path;
    bool IsWritable() const { return perms.size() >= 2 && perms[1] == 'w'; }
    bool IsExec() const { return perms.size() >= 3 && perms[2] == 'x'; }
    uint64_t Size() const { return (end > start) ? (end - start) : 0; }
};

struct ModuleCluster {
    uint64_t base = 0, file_end = 0, bss_end = 0;
    bool has_exec = false, has_off0 = false;
    std::vector<MapSegment> writable_segs;
};

static bool PathEndsWithModule(const std::string& path, const std::string& mod_name) {
    if (path.size() < mod_name.size()) return false;
    if (path == mod_name) return true;
    const size_t pos = path.size() - mod_name.size();
    return path[pos - 1] == '/' && path.compare(pos, mod_name.size(), mod_name) == 0;
}

static std::vector<MapSegment> ReadProcMaps(int32_t pid) {
    std::vector<MapSegment> segs;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return segs;
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream iss(line);
        std::string rng, perms, off_s, dev, ino;
        if (!(iss >> rng >> perms >> off_s >> dev >> ino)) continue;
        const size_t dash = rng.find('-');
        if (dash == std::string::npos) continue;
        MapSegment seg{};
        seg.start = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
        seg.end = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
        seg.perms = perms;
        seg.file_off = std::strtoull(off_s.c_str(), nullptr, 16);
        std::string rest;
        std::getline(iss, rest);
        const size_t first = rest.find_first_not_of(" \t\r\n");
        if (first != std::string::npos) {
            const size_t last = rest.find_last_not_of(" \t\r\n");
            seg.path = rest.substr(first, last - first + 1);
        }
        if (seg.end > seg.start) segs.push_back(std::move(seg));
    }
    return segs;
}

static bool ResolveRealModuleCluster(const std::vector<MapSegment>& all_maps,
                                     const std::string& mod_name, ModuleCluster& out_real) {
    out_real = {};
    std::vector<size_t> idxs;
    for (size_t i = 0; i < all_maps.size(); ++i) {
        if (PathEndsWithModule(all_maps[i].path, mod_name)) idxs.push_back(i);
    }
    if (idxs.empty()) return false;
    std::vector<std::vector<size_t>> clusters;
    for (size_t idx : idxs) {
        const auto& seg = all_maps[idx];
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = all_maps[clusters.back().back()];
            const uint64_t gap = (seg.start >= prev.end) ? (seg.start - prev.end) : UINT64_MAX;
            if (gap > (64ULL << 20)) start_new = true;
            else if (seg.file_off == 0 && prev.file_off == 0 && !prev.IsExec() && prev.Size() >= (16ULL << 20))
                start_new = true;
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(idx);
    }
    uint64_t best_score = 0;
    for (const auto& cl : clusters) {
        ModuleCluster mc{};
        mc.base = all_maps[cl.front()].start;
        mc.file_end = all_maps[cl.back()].end;
        mc.bss_end = mc.file_end;
        mc.has_off0 = (all_maps[cl.front()].file_off == 0ULL);
        for (size_t idx : cl) {
            const auto& seg = all_maps[idx];
            if (seg.IsExec()) mc.has_exec = true;
            if (seg.IsWritable() && !seg.IsExec()) mc.writable_segs.push_back(seg);
        }
        if (!mc.has_exec) continue;
        const uint64_t score = (mc.file_end - mc.base) + (mc.has_off0 ? (1ULL << 40) : 0ULL);
        if (score > best_score) { best_score = score; out_real = std::move(mc); }
    }
    return out_real.base != 0;
}

static void AttachElfPtLoadBss(const byte_mem::Client& cli, const std::vector<MapSegment>& all_maps,
                               uint32_t page_size, ModuleCluster& mc) {
    bool attached = false;
    Elf64_Ehdr ehdr{};
    if ((cli.Read<Elf64_Ehdr>(mc.base, ehdr) || cli.ReadTextPatch(mc.base, &ehdr, sizeof(ehdr))) &&
        std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0 && ehdr.e_ident[EI_CLASS] == ELFCLASS64 &&
        ehdr.e_phnum > 0 && ehdr.e_phnum <= 32 && ehdr.e_phentsize == sizeof(Elf64_Phdr)) {
        std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
        const uint32_t pb = static_cast<uint32_t>(phdrs.size() * sizeof(Elf64_Phdr));
        if (cli.ReadRaw(mc.base + ehdr.e_phoff, phdrs.data(), pb) ||
            cli.ReadTextPatch(mc.base + ehdr.e_phoff, phdrs.data(), pb)) {
            const uint64_t pg = (page_size >= 4096U) ? static_cast<uint64_t>(page_size) : 4096ULL;
            const uint64_t mask = pg - 1ULL;
            for (const auto& ph : phdrs) {
                if (ph.p_type != PT_LOAD || ph.p_memsz <= ph.p_filesz) continue;
                const uint64_t s = (mc.base + ph.p_vaddr + ph.p_filesz + mask) & ~mask;
                const uint64_t e = (mc.base + ph.p_vaddr + ph.p_memsz + mask) & ~mask;
                if (e <= s || (e - s) > (192ULL << 20)) continue;
                bool cov = false;
                for (const auto& ex : mc.writable_segs) if (ex.start <= s && ex.end >= e) { cov = true; break; }
                if (!cov) {
                    mc.writable_segs.push_back(MapSegment{ s, e, 0, "rw-p", "[elf:PT_LOAD.bss]" });
                    if (e > mc.bss_end) mc.bss_end = e;
                    attached = true;
                }
            }
        }
    }
    if (!attached) {
        uint64_t cursor = mc.file_end;
        for (const auto& m : all_maps) {
            if (m.start < cursor) continue;
            if ((m.start - cursor) > (256ULL << 10)) break;
            if (!m.IsWritable() || m.IsExec()) break;
            const bool is_bss = m.path.empty() || m.path == "[anon]" || m.path.find("[anon:.bss") == 0;
            if (!is_bss) break;
            mc.writable_segs.push_back(MapSegment{ m.start, m.end, 0, m.perms, "[maps:anon.bss]" });
            cursor = m.end;
            if (m.end > mc.bss_end) mc.bss_end = m.end;
        }
    }
}

struct MemoryRegionBuf {
    uint64_t start = 0, size = 0;
    std::vector<uint8_t> data, page_valid;
    uint32_t page_size = 4096, resident = 0;
};

static bool ReadRegionPageSafe(const byte_mem::Client& cli, uint64_t start, uint64_t size,
                               uint32_t page_size, MemoryRegionBuf& out) {
    out = {};
    out.start = start; out.size = size;
    out.page_size = (page_size >= 4096U) ? page_size : 4096U;
    if (out.size == 0 || out.size > (192ULL << 20)) return false;
    out.data.assign(static_cast<size_t>(out.size), 0U);
    const uint32_t total_pages = static_cast<uint32_t>((out.size + out.page_size - 1U) / out.page_size);
    out.page_valid.assign(total_pages, 0U);
    std::vector<byte_batch_item> batch;
    batch.reserve(BYTE_MAX_BATCH_OPS);
    for (uint32_t p0 = 0; p0 < total_pages; p0 += BYTE_MAX_BATCH_OPS) {
        batch.clear();
        const uint32_t cnt = std::min<uint32_t>(BYTE_MAX_BATCH_OPS, total_pages - p0);
        for (uint32_t i = 0; i < cnt; ++i) {
            const uint64_t off = static_cast<uint64_t>(p0 + i) * out.page_size;
            byte_batch_item it{};
            it.target_addr = out.start + off;
            it.user_buf = reinterpret_cast<uint64_t>(out.data.data() + off);
            it.size = static_cast<uint32_t>(std::min<uint64_t>(out.page_size, out.size - off));
            batch.push_back(it);
        }
        if (cli.BatchRead(batch)) {
            for (uint32_t i = 0; i < cnt; ++i) {
                if (batch[i].status == 0) { out.page_valid[p0 + i] = 1U; out.resident++; }
            }
        }
    }
    return out.resident > 0;
}

class DynamicFNameResolver {
public:
    bool Ready() const { return ready_; }

    bool Discover(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                  uint64_t mod_base, uint64_t mod_end, DiscoveredMhoOffsets& o) {
        int best_score = 0;
        for (int pass = 0; pass < 2 && best_score == 0; ++pass) {
            for (const auto& reg : regs) {
                if (reg.size < 0x100) continue;
                for (size_t off = 0; off + 0x40 <= reg.size; off += 4) {
                    const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
                    if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 4; continue; }
                    uint32_t cur_blk = 0, cur_cur = 0;
                    std::memcpy(&cur_blk, reg.data.data() + off, 4);
                    std::memcpy(&cur_cur, reg.data.data() + off + 4, 4);
                    if (cur_blk < 1U || cur_blk > 16384U || cur_cur > 0x100000U) continue;
                    if (cur_blk == 1U && cur_cur == 0U) continue;
                    const size_t blk_delta = ((off & 7U) == 0U) ? 8U : 12U;
                    if (off + blk_delta + 24U > reg.size) continue;
                    uint64_t b0 = 0, b1 = 0, b2 = 0;
                    std::memcpy(&b0, reg.data.data() + off + blk_delta, 8);
                    std::memcpy(&b1, reg.data.data() + off + blk_delta + 8, 8);
                    if (!IsHeapPtr(b0, mod_base, mod_end) || !IsHeapPtr(b1, mod_base, mod_end) || b0 == b1) continue;
                    if (cur_blk >= 2U) {
                        std::memcpy(&b2, reg.data.data() + off + blk_delta + 16, 8);
                        if (!IsHeapPtr(b2, mod_base, mod_end) || b1 == b2) continue;
                    }
                    uint8_t sample[256] = {};
                    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(b0), sample, sizeof(sample))) continue;
                    auto try_cal = [&](uint8_t xk, uint32_t hsz, const uint8_t* dec, int bsc) {
                        size_t pn = 0, pb = 0;
                        if (!ContainsBytes(dec, 64, "None", &pn) || pn != hsz) return;
                        const bool hbp = ContainsBytes(dec, 256, "ByteProperty", &pb);
                        if (!hbp && !ContainsBytes(dec, 256, "IntProperty")) return;
                        uint16_t h0 = 0; std::memcpy(&h0, sample, 2);
                        uint32_t sh = 6U;
                        for (uint32_t cand : {6U, 1U, 2U, 5U}) {
                            if (((h0 >> cand) & 0x3FFU) == 4U) { sh = cand; break; }
                        }
                        uint32_t strd = (hbp && pb >= hsz && (pb - hsz) == 8U) ? 4U : 2U;
                        if (bsc > best_score) {
                            best_score = bsc;
                            blocks_va_ = reg.start + off + blk_delta;
                            cur_block_ = cur_blk;
                            hdr_bytes_ = hsz; len_shift_ = sh; stride_ = strd; xor_key_ = xk;
                            ready_ = true;
                            o.rva_fname_cur = { (reg.start + off) - mod_base, true, "FNamePool.CurrentBlock" };
                            o.rva_fname_blocks = { blocks_va_ - mod_base, true, "FNamePool.Blocks[0]" };
                            o.fname_hdr = hsz; o.fname_shift = sh; o.fname_stride = strd; o.fname_xor = xk;
                        }
                    };
                    for (uint32_t hsz : {2U, 4U}) {
                        if (sample[hsz] == 'N' && sample[hsz + 1] == 'o' && sample[hsz + 2] == 'n' && sample[hsz + 3] == 'e')
                            try_cal(0U, hsz, sample, 200);
                    }
                    if (best_score < 200) {
                        for (uint32_t hsz : {2U, 4U}) {
                            const uint8_t k = static_cast<uint8_t>(sample[hsz] ^ 'N');
                            if (k == 0U) continue;
                            if ((sample[hsz + 1] ^ k) == 'o' && (sample[hsz + 2] ^ k) == 'n' && (sample[hsz + 3] ^ k) == 'e') {
                                uint8_t dec[256];
                                for (size_t i = 0; i < sizeof(dec); ++i) dec[i] = static_cast<uint8_t>(sample[i] ^ k);
                                try_cal(k, hsz, dec, 150);
                            }
                        }
                    }
                }
            }
        }
        return ready_;
    }

    std::string Get(const byte_mem::Client& cli, uint32_t idx) {
        if (!ready_) return "";
        if (idx == 0) return "None";
        auto it = cache_.find(idx);
        if (it != cache_.end()) return it->second;
        const uint32_t blk = idx >> 16;
        const uint32_t off = (idx & 0xFFFFU) * stride_;
        if (blk > cur_block_ + 32U || blk >= 8192U) return "";
        uint64_t bptr = 0;
        auto bit = blocks_.find(blk);
        if (bit != blocks_.end()) bptr = bit->second;
        else {
            uint64_t rb = 0;
            if (!cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, rb) || !IsValidPtr(rb)) return "";
            bptr = byte_mem::Client::UntagUserPtr(rb);
            blocks_[blk] = bptr;
        }
        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0; std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> len_shift_);
        if (len == 0 || len > 128U) return "";
        std::string out; out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[hdr_bytes_ + i] ^ xor_key_);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 128U; ++i) {
                uint16_t wc = 0; std::memcpy(&wc, buf + hdr_bytes_ + i * 2, 2);
                wc ^= xor_key_;
                if (wc >= 32 && wc < 127) out.push_back(static_cast<char>(wc));
            }
        }
        if (cache_.size() < 131072U) cache_[idx] = out;
        return out;
    }

private:
    bool ready_ = false;
    uint64_t blocks_va_ = 0;
    uint32_t cur_block_ = 0, hdr_bytes_ = 2, len_shift_ = 6, stride_ = 2;
    uint8_t xor_key_ = 0;
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> cache_;
};

struct GObjMeta {
    uint64_t objs_va = 0, objs_ptr = 0;
    int32_t num_el = 0, num_ch = 0;
    uint32_t chunk_sz = 65536, stride = 24;
};

static std::string ObjName(const byte_mem::Client& cli, DynamicFNameResolver& fn, uint64_t obj, uint64_t noff) {
    if (!IsValidPtr(obj)) return "";
    uint32_t fi = 0;
    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(obj) + noff, fi)) return "";
    return fn.Get(cli, fi);
}

static uint64_t ObjClass(const byte_mem::Client& cli, uint64_t obj, uint64_t coff) {
    if (!IsValidPtr(obj)) return 0ULL;
    uint64_t c = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(obj) + coff, c)) return 0ULL;
    c = byte_mem::Client::UntagUserPtr(c);
    return IsValidPtr(c) ? c : 0ULL;
}

static bool DiscoverGUObjectArray(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                                  uint64_t mod_base, uint64_t mod_end, GObjMeta& meta, DiscoveredMhoOffsets& o) {
    for (const auto& reg : regs) {
        if (reg.size < 0x40) continue;
        for (size_t off = 0; off + 32 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }
            uint64_t objs = 0; std::memcpy(&objs, reg.data.data() + off, 8);
            if (!IsHeapPtr(objs, mod_base, mod_end)) continue;
            uint64_t pa = 0; std::memcpy(&pa, reg.data.data() + off + 8, 8);
            if (pa != 0ULL && !IsHeapPtr(pa, mod_base, mod_end)) continue;
            int32_t me = 0, ne = 0, mc = 0, nc = 0;
            std::memcpy(&me, reg.data.data() + off + 16, 4);
            std::memcpy(&ne, reg.data.data() + off + 20, 4);
            std::memcpy(&mc, reg.data.data() + off + 24, 4);
            std::memcpy(&nc, reg.data.data() + off + 28, 4);
            if (!(me >= 16384 && me <= 16777216 && ne >= 4096 && ne <= me && mc >= 1 && mc <= 2048 && nc >= 1 && nc <= mc)) continue;
            uint32_t csz_found = 0;
            for (uint32_t csz : {65536U, 16384U, 32768U, 131072U}) {
                const int32_t enc = static_cast<int32_t>((static_cast<uint64_t>(ne) + csz - 1U) / csz);
                if (std::abs(nc - enc) <= 1) { csz_found = csz; break; }
            }
            if (!csz_found) continue;
            uint64_t ch0 = 0;
            if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(objs), ch0) || !IsHeapPtr(ch0, mod_base, mod_end)) continue;
            uint8_t c0[256] = {};
            if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(ch0), c0, sizeof(c0))) continue;
            auto sc_st = [&](uint32_t st) {
                int g = 0;
                for (uint32_t k = 0; k < 8 && (k * st + 8U) <= sizeof(c0); ++k) {
                    uint64_t p = 0; std::memcpy(&p, c0 + k * st, 8);
                    if (IsHeapPtr(p, mod_base, mod_end)) g++;
                }
                return g;
            };
            uint32_t best_st = 24U; int best_sc = sc_st(24U);
            for (uint32_t st : {16U, 32U}) { int s = sc_st(st); if (s > best_sc) { best_sc = s; best_st = st; } }
            if (best_sc < 3) continue;
            meta.objs_va = reg.start + off;
            meta.objs_ptr = byte_mem::Client::UntagUserPtr(objs);
            meta.num_el = ne; meta.num_ch = nc; meta.chunk_sz = csz_found; meta.stride = best_st;
            o.rva_guobj = { meta.objs_va - mod_base, true, "TUObjectArray::Objects" };
            o.uobj_chunk_sz = csz_found; o.uobj_stride = best_st;
            return true;
        }
    }
    return false;
}

static bool ReadChunkStrideAligned(const byte_mem::Client& cli, uint64_t chunk_ptr,
                                   int32_t in_chunk, uint32_t stride, uint32_t page_size,
                                   std::vector<uint64_t>& out_objs) {
    out_objs.clear();
    if (!IsValidPtr(chunk_ptr) || in_chunk <= 0) return false;
    MemoryRegionBuf buf;
    if (!ReadRegionPageSafe(cli, byte_mem::Client::UntagUserPtr(chunk_ptr),
                            static_cast<uint64_t>(in_chunk) * stride, page_size, buf)) return false;
    out_objs.reserve(static_cast<size_t>(in_chunk));
    for (int32_t i = 0; i < in_chunk; ++i) {
        const uint64_t bo = static_cast<uint64_t>(i) * stride;
        const uint32_t pg = static_cast<uint32_t>(bo / buf.page_size);
        if (pg >= buf.page_valid.size() || !buf.page_valid[pg]) continue;
        uint64_t obj = 0; std::memcpy(&obj, buf.data.data() + bo, 8);
        obj = byte_mem::Client::UntagUserPtr(obj);
        if (IsValidPtr(obj)) out_objs.push_back(obj);
    }
    return !out_objs.empty();
}

static bool CalibrateUObjectHeader(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                   const GObjMeta& gobj, DiscoveredMhoOffsets& o) {
    uint64_t ch0 = 0;
    if (!cli.Read<uint64_t>(gobj.objs_ptr, ch0) || !IsValidPtr(ch0)) return false;
    std::vector<uint8_t> raw(static_cast<size_t>(64) * gobj.stride, 0U);
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(ch0), raw.data(), static_cast<uint32_t>(raw.size()))) return false;
    std::vector<uint64_t> objs;
    for (int i = 0; i < 64; ++i) {
        uint64_t p = 0; std::memcpy(&p, raw.data() + static_cast<size_t>(i) * gobj.stride, 8);
        if (IsValidPtr(p)) objs.push_back(byte_mem::Client::UntagUserPtr(p));
    }
    if (objs.size() < 8U) return false;
    const std::pair<uint64_t, uint64_t> pairs[] = {
        {0x10ULL, 0x20ULL}, {0x10ULL, 0x18ULL}, {0x08ULL, 0x10ULL}, {0x18ULL, 0x20ULL}
    };
    int best_h = 0; uint64_t bc = 0x10ULL, bn = 0x20ULL;
    for (const auto& pr : pairs) {
        int h = 0;
        for (size_t i = 0; i < std::min<size_t>(objs.size(), 32U); ++i) {
            uint64_t cp = ObjClass(cli, objs[i], pr.first);
            if (!IsValidPtr(cp)) continue;
            std::string nm = ObjName(cli, fn, cp, pr.second);
            if (nm == "Class" || nm == "Package" || nm == "ScriptStruct" || nm == "Function") h++;
        }
        if (h > best_h) { best_h = h; bc = pr.first; bn = pr.second; }
    }
    if (best_h < 3) return false;
    uint64_t bo = (bn == 0x20ULL) ? 0x18ULL : 0x20ULL;
    int boh = 0;
    for (uint64_t oo : {0x18ULL, 0x20ULL, 0x28ULL}) {
        if (oo == bc || oo == bn) continue;
        int oh = 0;
        for (size_t i = 0; i < std::min<size_t>(objs.size(), 32U); ++i) {
            uint64_t op = 0;
            if (!cli.Read<uint64_t>(objs[i] + oo, op) || !IsValidPtr(op)) continue;
            std::string ocn = ObjName(cli, fn, ObjClass(cli, op, bc), bn);
            if (ocn == "Package" || ocn == "Class") oh++;
        }
        if (oh > boh) { boh = oh; bo = oo; }
    }
    o.uobj_cls   = { bc, true, "UObject::ClassPrivate" };
    o.uobj_name  = { bn, true, "UObject::NamePrivate" };
    o.uobj_outer = { bo, boh >= 2, "UObject::OuterPrivate" };
    return true;
}

static bool CalibrateUe5Reflection(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                   uint64_t cls_actor, uint64_t mod_base, uint64_t mod_end,
                                   DiscoveredMhoOffsets& o) {
    uint8_t abuf[0xC0] = {};
    if (!cli.ReadRaw(cls_actor, abuf, sizeof(abuf))) return false;
    for (uint32_t soff = 0x28U; soff + 8U <= sizeof(abuf); soff += 8U) {
        uint64_t p = 0; std::memcpy(&p, abuf + soff, 8);
        if (IsHeapPtr(p, mod_base, mod_end) && ObjName(cli, fn, byte_mem::Client::UntagUserPtr(p), o.uobj_name.val) == "Object") {
            o.ref_super = soff; break;
        }
    }
    static const std::set<std::string> kActorProps = {
        "RootComponent", "Owner", "Instigator", "bHidden", "RemoteRole", "Role", "CustomTimeDilation"
    };
    for (uint32_t cpo = 0x28U; cpo + 8U <= sizeof(abuf); cpo += 8U) {
        if (cpo == o.ref_super) continue;
        uint64_t head = 0; std::memcpy(&head, abuf + cpo, 8);
        if (!IsHeapPtr(head, mod_base, mod_end)) continue;
        head = byte_mem::Client::UntagUserPtr(head);
        uint8_t n0[0x90] = {};
        if (!cli.ReadRaw(head, n0, sizeof(n0))) continue;
        for (uint32_t no = 0x08U; no <= 0x40U; no += 8U) {
            uint64_t nxt0 = 0; std::memcpy(&nxt0, n0 + no, 8);
            if (!IsHeapPtr(nxt0, mod_base, mod_end) || byte_mem::Client::UntagUserPtr(nxt0) == head) continue;
            for (uint32_t mo = 0x08U; mo <= 0x48U; mo += 4U) {
                if (mo == no || mo == no + 4U) continue;
                uint64_t cur = head, root_node = 0, owner_node = 0, bhid_node = 0;
                std::set<uint64_t> seen;
                int vnames = 0, ahits = 0;
                for (int step = 0; step < 512 && IsHeapPtr(cur, mod_base, mod_end) && seen.insert(cur).second; ++step) {
                    uint8_t nb[0x90] = {};
                    if (!cli.ReadRaw(cur, nb, sizeof(nb))) break;
                    uint32_t fi = 0; std::memcpy(&fi, nb + mo, 4);
                    const std::string nm = fn.Get(cli, fi);
                    if (!nm.empty() && nm != "None" && nm.size() <= 64) {
                        vnames++;
                        if (kActorProps.count(nm)) ahits++;
                        if (nm == "RootComponent" && !root_node) root_node = cur;
                        else if (nm == "Owner" && !owner_node) owner_node = cur;
                        else if (nm == "bHidden" && !bhid_node) bhid_node = cur;
                    }
                    uint64_t nxt = 0; std::memcpy(&nxt, nb + no, 8);
                    cur = byte_mem::Client::UntagUserPtr(nxt);
                    if (step >= 12 && vnames < 3) break;
                }
                if (ahits >= 2 && root_node != 0) {
                    uint8_t rb[0x98] = {}, ob[0x98] = {};
                    cli.ReadRaw(root_node, rb, sizeof(rb));
                    if (owner_node) cli.ReadRaw(owner_node, ob, sizeof(ob));
                    for (uint32_t oo = 0x30U; oo <= 0x80U; oo += 4U) {
                        if (oo == no || oo == mo) continue;
                        uint32_t vr = 0; std::memcpy(&vr, rb + oo, 4);
                        if (vr < 0x40U || vr > 0x400U || (vr & 7U) != 0U) continue;
                        if (owner_node) {
                            uint32_t vo = 0; std::memcpy(&vo, ob + oo, 4);
                            if (vo < 0x40U || vo > 0x400U || (vo & 7U) != 0U || vo == vr) continue;
                        }
                        o.ref_child_props = cpo; o.ref_ff_next = no; o.ref_ff_name = mo; o.ref_fp_offset = oo;
                        o.actor_root_comp = { vr, true, "AActor::RootComponent" };
                        for (uint32_t co = 0x00U; co <= 0x38U; co += 8U) {
                            if (co == no || co == mo) continue;
                            uint64_t fc = 0; std::memcpy(&fc, rb + co, 8);
                            fc = byte_mem::Client::UntagUserPtr(fc);
                            if (!IsValidPtr(fc)) continue;
                            for (uint32_t cno : {0x00U, 0x08U, static_cast<uint32_t>(o.uobj_name.val)}) {
                                uint32_t tf = 0;
                                if (cli.Read<uint32_t>(fc + cno, tf) && fn.Get(cli, tf) == "ObjectProperty") {
                                    o.ref_ff_class = co; o.ref_ff_cls_name = cno; break;
                                }
                            }
                        }
                        if (bhid_node) {
                            uint8_t bb[0x98] = {};
                            if (cli.ReadRaw(bhid_node, bb, sizeof(bb))) {
                                for (uint32_t bo = 0x60U; bo < 0x90U; ++bo) {
                                    if (bb[bo - 2U] == 1U && bb[bo] != 0U && (bb[bo] & (bb[bo] - 1U)) == 0U) {
                                        o.ref_fp_bool_mask = bo; break;
                                    }
                                }
                            }
                        }
                        o.refl_ok = true;
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

static std::vector<ReflectedProp> CollectClassProps(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                                    uint64_t cls_ptr, const DiscoveredMhoOffsets& o,
                                                    bool walk_super = true, int max_depth = 12) {
    std::vector<ReflectedProp> out;
    if (!o.refl_ok) return out;
    std::set<std::string> seen_names;
    std::set<uint64_t> seen_cls;
    uint64_t cur_cls = byte_mem::Client::UntagUserPtr(cls_ptr);
    for (int depth = 0; depth < max_depth && IsValidPtr(cur_cls) && seen_cls.insert(cur_cls).second; ++depth) {
        const std::string owner_nm = ObjName(cli, fn, cur_cls, o.uobj_name.val);
        if (owner_nm == "Object" || owner_nm.empty()) break;
        uint64_t head = 0;
        if (cli.Read<uint64_t>(cur_cls + o.ref_child_props, head) && IsValidPtr(head)) {
            uint64_t cur = byte_mem::Client::UntagUserPtr(head);
            std::set<uint64_t> seen_f;
            for (int step = 0; step < 1024 && IsValidPtr(cur) && seen_f.insert(cur).second; ++step) {
                uint8_t buf[0x98] = {};
                if (!cli.ReadRaw(cur, buf, sizeof(buf))) break;
                uint64_t fcls = 0, nxt = 0; uint32_t fi = 0, poff = 0;
                std::memcpy(&fcls, buf + o.ref_ff_class, 8);
                std::memcpy(&nxt,  buf + o.ref_ff_next, 8);
                std::memcpy(&fi,   buf + o.ref_ff_name, 4);
                std::memcpy(&poff, buf + o.ref_fp_offset, 4);
                const std::string pnm = fn.Get(cli, fi);
                if (!pnm.empty() && pnm != "None" && poff < 0x20000U && seen_names.insert(pnm).second) {
                    ReflectedProp rp{};
                    rp.name = pnm; rp.owner_cls = owner_nm; rp.offset = poff;
                    rp.byte_mask = (buf[o.ref_fp_bool_mask] != 0U) ? buf[o.ref_fp_bool_mask] : 0xFFU;
                    fcls = byte_mem::Client::UntagUserPtr(fcls);
                    if (IsValidPtr(fcls)) {
                        uint32_t tf = 0;
                        if (cli.Read<uint32_t>(fcls + o.ref_ff_cls_name, tf)) rp.type = fn.Get(cli, tf);
                    }
                    out.push_back(std::move(rp));
                }
                cur = byte_mem::Client::UntagUserPtr(nxt);
            }
        }
        if (!walk_super) break;
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur_cls + o.ref_super, sup)) break;
        cur_cls = byte_mem::Client::UntagUserPtr(sup);
    }
    return out;
}

static bool ApplyProp(const std::vector<ReflectedProp>& props, const char* name, FieldVal& dst) {
    for (const auto& p : props) {
        if (p.name == name) { dst.val = p.offset; dst.verified = true; return true; }
    }
    return false;
}

static bool ReadUeEnumMap(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                          uint64_t enum_obj, std::unordered_map<std::string, uint32_t>& out_map) {
    out_map.clear();
    uint8_t eb[0x80] = {};
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(enum_obj), eb, sizeof(eb))) return false;
    for (uint32_t o = 0x30U; o + 16U <= sizeof(eb); o += 8U) {
        uint64_t d = 0; int32_t cnt = 0, mx = 0;
        std::memcpy(&d, eb + o, 8); std::memcpy(&cnt, eb + o + 8, 4); std::memcpy(&mx, eb + o + 12, 4);
        if (!IsValidPtr(d) || cnt < 20 || cnt > 4096 || mx < cnt || mx > 8192) continue;
        const int32_t rn = std::min<int32_t>(cnt, 2048);
        std::vector<uint8_t> raw(static_cast<size_t>(rn) * 16U, 0U);
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(d), raw.data(), static_cast<uint32_t>(raw.size()))) continue;
        std::unordered_map<std::string, uint32_t> tmp;
        for (int32_t i = 0; i < rn; ++i) {
            uint32_t fi = 0; int64_t val = 0;
            std::memcpy(&fi, raw.data() + static_cast<size_t>(i) * 16U, 4);
            std::memcpy(&val, raw.data() + static_cast<size_t>(i) * 16U + 8U, 8);
            const std::string nm = fn.Get(cli, fi);
            const size_t sep = nm.rfind("::");
            if (sep != std::string::npos && val >= 0 && val < 4096) {
                tmp[nm.substr(sep + 2)] = static_cast<uint32_t>(val);
            }
        }
        if (tmp.size() >= 20U) { out_map = std::move(tmp); return true; }
    }
    return false;
}

static bool WriteHeaderHpp(const std::string& path, const DiscoveredMhoOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    auto e64 = [&](const char* k, const FieldVal& fv) {
        std::fprintf(f, "inline constexpr uint64_t %-24s = 0x%08llXULL; // [%s] %s\n",
                     k, static_cast<unsigned long long>(fv.val),
                     fv.verified ? "VERIFIED LIVE" : "FALLBACK", fv.note.c_str());
    };
    std::fprintf(f, "#pragma once\n#include <cstdint>\n// BYTE Engineering — MHO Auto-Generated Offsets (%s / %s)\nnamespace mho {\n",
                 o.game_ver.c_str(), o.timestamp.c_str());
    e64("kRvaFNamePoolCurBlock", o.rva_fname_cur);
    e64("kRvaFNamePoolBlocks",   o.rva_fname_blocks);
    e64("kRvaGUObjectArrayObjs", o.rva_guobj);
    e64("kRvaGWorld",            o.rva_gworld);
    std::fprintf(f, "inline constexpr uint32_t kFNameHeaderBytes = %uU;\n", o.fname_hdr);
    std::fprintf(f, "inline constexpr uint32_t kFNameLenShift    = %uU;\n", o.fname_shift);
    std::fprintf(f, "inline constexpr uint32_t kFNameStride      = %uU;\n", o.fname_stride);
    std::fprintf(f, "inline constexpr uint8_t  kFNameXorKey      = 0x%02XU;\n", o.fname_xor);
    std::fprintf(f, "inline constexpr uint32_t kUObjectChunkSize = %uU;\n", o.uobj_chunk_sz);
    std::fprintf(f, "inline constexpr uint32_t kUObjectItemStride= %uU;\n", o.uobj_stride);
    e64("kUObjectClassPrivate",  o.uobj_cls);
    e64("kUObjectOuterPrivate",  o.uobj_outer);
    e64("kUObjectNamePrivate",   o.uobj_name);
    std::fprintf(f, "inline constexpr uint64_t kUStructSuperStruct     = 0x%XULL;\n", o.ref_super);
    std::fprintf(f, "inline constexpr uint64_t kUStructChildProperties = 0x%XULL;\n", o.ref_child_props);
    std::fprintf(f, "inline constexpr uint32_t kFFieldClass            = 0x%XU;\n", o.ref_ff_class);
    std::fprintf(f, "inline constexpr uint32_t kFFieldNext             = 0x%XU;\n", o.ref_ff_next);
    std::fprintf(f, "inline constexpr uint32_t kFFieldName             = 0x%XU;\n", o.ref_ff_name);
    std::fprintf(f, "inline constexpr uint32_t kFPropOffset            = 0x%XU;\n", o.ref_fp_offset);
    std::fprintf(f, "inline constexpr uint32_t kFBoolByteMask          = 0x%XU;\n", o.ref_fp_bool_mask);
    e64("kWorldPersistentLevel", o.world_persistent_lvl);
    e64("kWorldLevels",          o.world_levels);
    e64("kWorldGameState",       o.world_game_state);
    e64("kWorldOwningGameInst",  o.world_owning_gi);
    e64("kLevelActorsArray",     o.level_actors);
    e64("kGameInstLocalPlayers", o.gi_local_players);
    e64("kLocalPlayerController",o.lp_player_controller);
    e64("kControllerAckPawn",    o.pc_ack_pawn);
    e64("kControllerCamManager", o.pc_cam_mgr);
    e64("kControllerPlayerState",o.pc_player_state);
    e64("kCamMgrPovPrimary",     o.cam_pov_primary);
    e64("kCamMgrPovFallback",    o.cam_pov_fallback);
    e64("kPovFovOff",            o.pov_fov_off);
    std::fprintf(f, "inline constexpr uint32_t kLwcIsDouble = %uU;\n", o.lwc_double);
    e64("kActorTimeDilation",    o.actor_time_dilation);
    e64("kActorRootComponent",   o.actor_root_comp);
    e64("kSceneRelLocation",     o.scene_rel_loc);
    e64("kSceneRelRotation",     o.scene_rel_rot);
    e64("kCharacterMesh",        o.char_mesh);
    e64("kMeshBoneArray",        o.mesh_bone_array);
    e64("kCharAttrComp",         o.char_attr_comp);
    e64("kCharSurvivalComp",     o.char_survival_comp);
    e64("kSurvivalMaxWeight",    o.survival_max_weight);
    e64("kSurvivalCurrWeight",   o.survival_curr_weight);
    e64("kMonsterIdNative",      o.mon_id_native);
    e64("kMonsterIsBoss",        o.mon_is_boss);
    e64("kMonsterIsSmall",       o.mon_is_small);
    e64("kMonsterAttrComp",      o.mon_attr_comp);
    e64("kMonsterBreakPartComp", o.mon_break_comp);
    e64("kBreakPartBonus",       o.break_bonus);
    e64("kMonsterStateViewComp", o.mon_state_view);
    e64("kStateViewBrokenParts", o.state_broken_parts);
    e64("kMonsterAdlComp",       o.mon_adl_comp);
    e64("kAdlMoveSpeedMult",     o.adl_move_mult);
    e64("kMonsterAttackSpeed",   o.mon_atk_speed);
    e64("kAttrCollectionOff",    o.attr_collection_off);
    std::fprintf(f, "} // namespace mho\n");
    std::fclose(f);
    return true;
}

static bool WriteOffsetsIni(const std::string& path, const DiscoveredMhoOffsets& o, bool core_ok) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    auto kv = [&](const char* k, uint64_t v) {
        std::fprintf(f, "%s=0x%llX\n", k, static_cast<unsigned long long>(v));
    };
    std::fprintf(f, "# MHO Runtime Profile (%s / %s / Map=%s)\n", o.game_ver.c_str(), o.timestamp.c_str(), o.map_name.c_str());
    std::fprintf(f, "updater_ver=10\nCoreVerified=%d\ngame_version=%s\n", core_ok ? 1 : 0, o.game_ver.c_str());
    kv("kRvaFNamePoolCurBlock", o.rva_fname_cur.val);
    kv("kRvaFNamePoolBlocks",   o.rva_fname_blocks.val);
    kv("kRvaGUObjectArrayObjs", o.rva_guobj.val);
    kv("kRvaGWorld",            o.rva_gworld.val);
    kv("kFNameHeaderBytes",     o.fname_hdr);
    kv("kFNameLenShift",        o.fname_shift);
    kv("kFNameStride",          o.fname_stride);
    kv("kFNameXorKey",          o.fname_xor);
    kv("kUObjectChunkSize",     o.uobj_chunk_sz);
    kv("kUObjectItemStride",    o.uobj_stride);
    kv("kUObjectClassPrivate",  o.uobj_cls.val);
    kv("kUObjectOuterPrivate",  o.uobj_outer.val);
    kv("kUObjectNamePrivate",   o.uobj_name.val);
    kv("kUStructSuperStruct",   o.ref_super);
    kv("kUStructChildProperties", o.ref_child_props);
    kv("kFFieldClass",          o.ref_ff_class);
    kv("kFFieldNext",           o.ref_ff_next);
    kv("kFFieldName",           o.ref_ff_name);
    kv("kFPropOffset",          o.ref_fp_offset);
    kv("kFBoolByteMask",        o.ref_fp_bool_mask);
    kv("kWorldPersistentLevel", o.world_persistent_lvl.val);
    kv("kWorldLevels",          o.world_levels.val);
    kv("kWorldGameState",       o.world_game_state.val);
    kv("kWorldOwningGameInst",  o.world_owning_gi.val);
    kv("kLevelActorsArray",     o.level_actors.val);
    kv("kGameInstLocalPlayers", o.gi_local_players.val);
    kv("kLocalPlayerController",o.lp_player_controller.val);
    kv("kControllerAckPawn",    o.pc_ack_pawn.val);
    kv("kControllerCamManager", o.pc_cam_mgr.val);
    kv("kControllerPlayerState",o.pc_player_state.val);
    kv("kCamMgrPovPrimary",     o.cam_pov_primary.val);
    kv("kCamMgrPovFallback",    o.cam_pov_fallback.val);
    kv("kPovFovOff",            o.pov_fov_off.val);
    kv("kLwcIsDouble",          o.lwc_double);
    kv("kActorTimeDilation",    o.actor_time_dilation.val);
    kv("kActorRootComponent",   o.actor_root_comp.val);
    kv("kSceneRelLocation",     o.scene_rel_loc.val);
    kv("kSceneRelRotation",     o.scene_rel_rot.val);
    kv("kCharacterMesh",        o.char_mesh.val);
    kv("kMeshBoneArray",        o.mesh_bone_array.val);
    kv("kCharAttrComp",         o.char_attr_comp.val);
    kv("kCharSurvivalComp",     o.char_survival_comp.val);
    kv("kSurvivalMaxWeight",    o.survival_max_weight.val);
    kv("kSurvivalCurrWeight",   o.survival_curr_weight.val);
    kv("kMonsterIdNative",      o.mon_id_native.val);
    kv("kMonsterIsBoss",        o.mon_is_boss.val);
    kv("kMonsterIsSmall",       o.mon_is_small.val);
    kv("kMonsterAttrComp",      o.mon_attr_comp.val);
    kv("kMonsterBreakPartComp", o.mon_break_comp.val);
    kv("kBreakPartBonus",       o.break_bonus.val);
    kv("kMonsterStateViewComp", o.mon_state_view.val);
    kv("kStateViewBrokenParts", o.state_broken_parts.val);
    kv("kMonsterAdlComp",       o.mon_adl_comp.val);
    kv("kAdlMoveSpeedMult",     o.adl_move_mult.val);
    kv("kMonsterAttackSpeed",   o.mon_atk_speed.val);
    kv("kAttrCollectionOff",    o.attr_collection_off.val);
    kv("kAttrIdxAttack",        o.idx_attack);
    kv("kAttrIdxDefence",       o.idx_defence);
    kv("kAttrIdxMaxHealth",     o.idx_max_health);
    kv("kAttrIdxAffinityRate",  o.idx_affinity_rate);
    kv("kAttrIdxAffinityDamage",o.idx_affinity_dmg);
    kv("kAttrIdxBonusDamage",   o.idx_bonus_dmg);
    kv("kAttrIdxPhysDmgPct",    o.idx_phys_dmg_pct);
    kv("kAttrIdxDmgPct",        o.idx_dmg_pct);
    kv("kAttrIdxDmgResPct",     o.idx_dmg_res_pct);
    kv("kAttrIdxStaminaMax",    o.idx_stamina_max);
    kv("kAttrIdxHealth",        o.idx_health);
    kv("kAttrIdxCombineEnergy", o.idx_combine_en);
    kv("kAttrIdxCombineEnergyMax", o.idx_combine_max);
    kv("kAttrIdxBowEnergy",     o.idx_bow_en);
    kv("kAttrIdxHbgBulletNum",  o.idx_hbg_bullet);
    kv("kAttrIdxStamina",       o.idx_stamina);
    kv("kAttrIdxSatiationMax",  o.idx_satiation_max);
    kv("kAttrIdxSatiation",     o.idx_satiation);
    kv("kAttrIdxPetStamina",    o.idx_pet_stamina);
    kv("kAttrIdxGliderEnergy",  o.idx_glider_en);
    kv("kAttrIdxGliderEnergyMax", o.idx_glider_max);
    kv("kAttrIdxCurRage",       o.idx_cur_rage);
    kv("kAttrIdxMaxRage",       o.idx_max_rage);
    kv("kAttrIdxCurMonStamina", o.idx_cur_mon_stam);
    kv("kAttrIdxMaxMonStamina", o.idx_max_mon_stam);
    kv("kAttrIdxPhysDmgRatio",  o.idx_phys_dmg_ratio);
    std::fclose(f);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path = "";
    std::string pkg_name = "com.garena.game.mho";
    std::string game_ver = "unknown";
    std::string ver_code = "0";
    std::string out_hpp, out_ini, out_report;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) dev_path = argv[++i];
        else if (std::strcmp(argv[i], "--pkg") == 0 && i + 1 < argc) pkg_name = argv[++i];
        else if (std::strcmp(argv[i], "--ver") == 0 && i + 1 < argc) game_ver = argv[++i];
        else if (std::strcmp(argv[i], "--vcode") == 0 && i + 1 < argc) ver_code = argv[++i];
        else if (std::strcmp(argv[i], "--out-hpp") == 0 && i + 1 < argc) out_hpp = argv[++i];
        else if (std::strcmp(argv[i], "--out-ini") == 0 && i + 1 < argc) out_ini = argv[++i];
        else if (std::strcmp(argv[i], "--out-report") == 0 && i + 1 < argc) out_report = argv[++i];
    }

    DiscoveredMhoOffsets out{};
    out.pkg = pkg_name; out.game_ver = game_ver; out.ver_code = ver_code;
    out.timestamp = CurrentTimestampUtc();

    DualLog log;
    log.Open(out_report);
    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — MH Outlanders (UE5.5) Auto-Offset Updater v1.0 (RO)\n");
    log.Printf("  Package: %s | Version: %s (code %s)\n", pkg_name.c_str(), game_ver.c_str(), ver_code.c_str());
    log.Printf("========================================================================\n");

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) {
        log.Printf("[ERROR] Cannot open kernel driver.\n"); return 1;
    }
    byte_info_req info{};
    if (!cli.GetInfo(info)) return 1;

    const int32_t pid = byte_mem::Client::FindPidByPackage(pkg_name.c_str());
    if (pid <= 0) { log.Printf("[ERROR] %s not running. Load into open world first!\n", pkg_name.c_str()); return 1; }
    cli.SetTargetPid(pid);

    const auto maps = ReadProcMaps(pid);
    ModuleCluster ue5{};
    if (!ResolveRealModuleCluster(maps, "libUnreal.so", ue5)) {
        log.Printf("[ERROR] libUnreal.so not found.\n"); return 1;
    }
    AttachElfPtLoadBss(cli, maps, info.page_size, ue5);
    log.Printf("[OK] PID=%d libUnreal.so=0x%016llx..0x%016llx (.bss end=0x%016llx)\n",
               pid, static_cast<unsigned long long>(ue5.base),
               static_cast<unsigned long long>(ue5.file_end),
               static_cast<unsigned long long>(ue5.bss_end));

    std::vector<MemoryRegionBuf> rw_regs;
    for (const auto& seg : ue5.writable_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
    }

    DynamicFNameResolver fnames;
    GObjMeta gobj{};
    if (!fnames.Discover(cli, rw_regs, ue5.base, ue5.bss_end, out) ||
        !DiscoverGUObjectArray(cli, rw_regs, ue5.base, ue5.bss_end, gobj, out)) {
        log.Printf("[ERROR] Core FNamePool / GUObjectArray discovery failed.\n");
        return 1;
    }
    CalibrateUObjectHeader(cli, fnames, gobj, out);
    log.Printf("[OK] FName=0x%08llX(xor=0x%02X) GUObj=0x%08llX(Num=%d) UObj=(Cls=+0x%llX Out=+0x%llX Nm=+0x%llX)\n",
               static_cast<unsigned long long>(out.rva_fname_blocks.val), out.fname_xor,
               static_cast<unsigned long long>(out.rva_guobj.val), gobj.num_el,
               static_cast<unsigned long long>(out.uobj_cls.val),
               static_cast<unsigned long long>(out.uobj_outer.val),
               static_cast<unsigned long long>(out.uobj_name.val));

    // Discover GWorld in .bss
    uint64_t gworld = 0, plevel = 0, pc = 0;
    {
        std::unordered_map<uint64_t, uint64_t> p2s;
        for (const auto& reg : rw_regs) {
            for (size_t off = 0; off + 8 <= reg.size; off += 8) {
                const uint32_t pg = static_cast<uint32_t>(off / reg.page_size);
                if (!reg.page_valid[pg]) { off = (static_cast<size_t>(pg + 1) * reg.page_size) - 8; continue; }
                uint64_t v = 0; std::memcpy(&v, reg.data.data() + off, 8);
                if (!IsHeapPtr(v, ue5.base, ue5.bss_end)) continue;
                uint64_t u = byte_mem::Client::UntagUserPtr(v);
                if (!p2s.count(u)) p2s[u] = reg.start + off;
            }
        }
        std::vector<uint64_t> uniq; uniq.reserve(p2s.size());
        for (const auto& kv : p2s) uniq.push_back(kv.first);
        struct H { uint8_t b[0x30]; };
        std::vector<H> hb(BYTE_MAX_BATCH_OPS);
        std::vector<byte_batch_item> batch;
        for (size_t base = 0; base < uniq.size() && !gworld; base += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, uniq.size() - base);
            batch.clear();
            for (size_t i = 0; i < n; ++i) {
                hb[i] = {};
                batch.push_back(byte_batch_item{ uniq[base + i], reinterpret_cast<uint64_t>(&hb[i]), sizeof(H), 0 });
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t i = 0; i < n; ++i) {
                if (batch[i].status != 0) continue;
                uint64_t vt = 0, cl = 0;
                std::memcpy(&vt, hb[i].b, 8); std::memcpy(&cl, hb[i].b + out.uobj_cls.val, 8);
                if (!IsModPtr(vt, ue5.base, ue5.file_end) || !IsHeapPtr(cl, ue5.base, ue5.bss_end)) continue;
                if (ObjName(cli, fnames, byte_mem::Client::UntagUserPtr(cl), out.uobj_name.val) != "World") continue;
                uint64_t w = uniq[base + i], lv = 0;
                if (cli.Read<uint64_t>(w + 0x30ULL, lv) && IsHeapPtr(lv, ue5.base, ue5.bss_end) &&
                    ObjName(cli, fnames, ObjClass(cli, lv, out.uobj_cls.val), out.uobj_name.val) == "Level") {
                    uint8_t wbuf[0x240] = {};
                    if (cli.ReadRaw(w, wbuf, sizeof(wbuf))) {
                        for (uint32_t gio = 0x180U; gio <= 0x220U; gio += 8U) {
                            uint64_t gi = 0; std::memcpy(&gi, wbuf + gio, 8);
                            if (!IsHeapPtr(gi, ue5.base, ue5.bss_end)) continue;
                            gi = byte_mem::Client::UntagUserPtr(gi);
                            if (ObjName(cli, fnames, ObjClass(cli, gi, out.uobj_cls.val), out.uobj_name.val).find("GameInstance") == std::string::npos) continue;
                            uint64_t lpa = 0, lp0 = 0, cpc = 0;
                            if (cli.Read<uint64_t>(gi + 0x38ULL, lpa) && IsHeapPtr(lpa, ue5.base, ue5.bss_end) &&
                                cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lpa), lp0) && IsHeapPtr(lp0, ue5.base, ue5.bss_end) &&
                                cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp0) + 0x30ULL, cpc) && IsHeapPtr(cpc, ue5.base, ue5.bss_end)) {
                                gworld = w; plevel = byte_mem::Client::UntagUserPtr(lv); pc = byte_mem::Client::UntagUserPtr(cpc);
                                out.rva_gworld = { p2s[w] - ue5.base, true, "UWorld*" };
                                out.world_owning_gi = { gio, true, "UWorld::OwningGameInstance" };
                                out.world_persistent_lvl = { 0x30ULL, true, "UWorld::PersistentLevel" };
                                out.map_name = ObjName(cli, fnames, w, out.uobj_name.val);
                                out.live_uworld_found = true;
                                break;
                            }
                        }
                    }
                }
                if (gworld) break;
            }
        }
    }

    // Scan GUObjectArray for core UClasses + EArashiAttribute UEnum
    static const std::set<std::string> kWantCls = {
        "Actor", "Pawn", "Character", "SceneComponent", "PlayerController",
        "PlayerCameraManager", "CameraCacheEntry", "MinimalViewInfo",
        "World", "Level", "GameInstance", "LocalPlayer", "GameStateBase",
        "BP_MHCharacter_C", "MHTsCharacter_C", "MHMonster_C", "MHMonsterBase",
        "MHAttributeComponent", "MonsterBreakablePartComponent_C",
        "MHMonsterStateViewComponent_C", "BP_ADLStateMachineComponent_C",
        "MHPlayerSurvivalStateComponent_C"
    };
    std::unordered_map<std::string, uint64_t> cmap;
    uint64_t arashi_enum_obj = 0ULL;

    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));
    uint64_t c_ucls = 0, c_str = 0, c_bp = 0, c_enm = 0;
    struct RawMini { uint8_t b[0x30]; };
    std::vector<uint64_t> objs;
    std::vector<RawMini> hdrs(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    for (int32_t ci = 0; ci < gobj.num_ch; ++ci) {
        const int32_t in_ch = std::min<int32_t>(static_cast<int32_t>(gobj.chunk_sz),
                                                gobj.num_el - ci * static_cast<int32_t>(gobj.chunk_sz));
        if (!ReadChunkStrideAligned(cli, chunks[static_cast<size_t>(ci)], in_ch, gobj.stride, info.page_size, objs)) continue;
        for (size_t bi = 0; bi < objs.size(); bi += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, objs.size() - bi);
            batch.clear();
            for (size_t k = 0; k < n; ++k) {
                hdrs[k] = {};
                batch.push_back(byte_batch_item{ objs[bi + k], reinterpret_cast<uint64_t>(&hdrs[k]), sizeof(RawMini), 0 });
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch[k].status != 0) continue;
                uint64_t rc = 0; uint32_t nidx = 0;
                std::memcpy(&rc, hdrs[k].b + out.uobj_cls.val, 8);
                std::memcpy(&nidx, hdrs[k].b + out.uobj_name.val, 4);
                const uint64_t c = byte_mem::Client::UntagUserPtr(rc);
                if (!IsValidPtr(c)) continue;
                bool is_meta = (c == c_ucls || c == c_str || c == c_bp);
                bool is_enm = (c == c_enm);
                if (!is_meta && !is_enm) {
                    const std::string cn = ObjName(cli, fnames, c, out.uobj_name.val);
                    if (cn == "Class") { c_ucls = c; is_meta = true; }
                    else if (cn == "ScriptStruct") { c_str = c; is_meta = true; }
                    else if (cn == "BlueprintGeneratedClass") { c_bp = c; is_meta = true; }
                    else if (cn == "Enum") { c_enm = c; is_enm = true; }
                }
                if (is_meta) {
                    const std::string nm = fnames.Get(cli, nidx);
                    if (kWantCls.count(nm) && !cmap.count(nm)) cmap[nm] = objs[bi + k];
                } else if (is_enm && !arashi_enum_obj) {
                    if (fnames.Get(cli, nidx) == "EArashiAttribute") arashi_enum_obj = objs[bi + k];
                }
            }
        }
    }

    // Calibrate UE5 Reflection & apply all reflected struct offsets
    if (cmap.count("Actor") && CalibrateUe5Reflection(cli, fnames, cmap["Actor"], ue5.base, ue5.bss_end, out)) {
        auto gp = [&](const char* nm) {
            return cmap.count(nm) ? CollectClassProps(cli, fnames, cmap[nm], out, true, 10) : std::vector<ReflectedProp>{};
        };
        const auto pw = gp("World"), pgi = gp("GameInstance"), plp = gp("LocalPlayer");
        const auto ppc = gp("PlayerController"), pcam = gp("PlayerCameraManager");
        const auto pcce = gp("CameraCacheEntry"), pmvi = gp("MinimalViewInfo");
        const auto pact = gp("Actor"), psc = gp("SceneComponent"), pchr = gp("Character");
        const auto pmh = gp("BP_MHCharacter_C"), pmts = gp("MHTsCharacter_C");
        const auto pmon = gp("MHMonster_C"), pmbase = gp("MHMonsterBase");
        const auto pattr = gp("MHAttributeComponent"), pbrk = gp("MonsterBreakablePartComponent_C");
        const auto psv = gp("MHMonsterStateViewComponent_C"), padl = gp("BP_ADLStateMachineComponent_C");
        const auto psurv = gp("MHPlayerSurvivalStateComponent_C");

        ApplyProp(pw, "PersistentLevel", out.world_persistent_lvl);
        ApplyProp(pw, "Levels", out.world_levels);
        ApplyProp(pw, "GameState", out.world_game_state);
        ApplyProp(pw, "OwningGameInstance", out.world_owning_gi);
        ApplyProp(pgi, "LocalPlayers", out.gi_local_players);
        ApplyProp(plp, "PlayerController", out.lp_player_controller);
        ApplyProp(ppc, "AcknowledgedPawn", out.pc_ack_pawn);
        ApplyProp(ppc, "PlayerCameraManager", out.pc_cam_mgr);
        ApplyProp(ppc, "PlayerState", out.pc_player_state);

        FieldVal pov_cce{ 0x10ULL, false, "" }, ccp{ 0, false, "" }, vt{ 0, false, "" };
        ApplyProp(pcce, "POV", pov_cce);
        if (ApplyProp(pcam, "CameraCachePrivate", ccp) || ApplyProp(pcam, "CameraCache", ccp)) {
            out.cam_pov_primary = { ccp.val + pov_cce.val, true, "CameraCachePrivate.POV" };
        }
        if (ApplyProp(pcam, "ViewTarget", vt)) {
            out.cam_pov_fallback = { vt.val + 0x10ULL, true, "ViewTarget.POV" };
        }
        ApplyProp(pmvi, "FOV", out.pov_fov_off);
        out.lwc_double = (out.pov_fov_off.val >= 0x30ULL) ? 1U : 0U;

        ApplyProp(pact, "CustomTimeDilation", out.actor_time_dilation);
        ApplyProp(pact, "RootComponent", out.actor_root_comp);
        ApplyProp(psc, "RelativeLocation", out.scene_rel_loc);
        ApplyProp(psc, "RelativeRotation", out.scene_rel_rot);
        ApplyProp(pchr, "Mesh", out.char_mesh);

        if (!ApplyProp(pmts, "AttributeComponent", out.char_attr_comp)) ApplyProp(pmh, "AttributeComponent", out.char_attr_comp);
        ApplyProp(pmh, "MHPlayerSurvivalStateComponent", out.char_survival_comp);
        ApplyProp(psurv, "MaxWeight", out.survival_max_weight);
        ApplyProp(psurv, "CurrWeight", out.survival_curr_weight);

        ApplyProp(pmbase, "MonsterIDNative", out.mon_id_native);
        ApplyProp(pmbase, "IsBossMonsterNative", out.mon_is_boss);
        ApplyProp(pmon, "bSmallMonster", out.mon_is_small);
        ApplyProp(pmon, "MHMonsterAttributeComponent", out.mon_attr_comp);
        ApplyProp(pmon, "MonsterBreakablePartComponent", out.mon_break_comp);
        ApplyProp(pbrk, "BreakableBonus", out.break_bonus);
        ApplyProp(pmon, "MHMonsterStateViewComponent", out.mon_state_view);
        ApplyProp(psv, "BrokenPartDatas", out.state_broken_parts);
        ApplyProp(pmon, "BP_ADLStateMachineComponent", out.mon_adl_comp);
        ApplyProp(padl, "MoveSpeedMultipy", out.adl_move_mult);
        ApplyProp(pmon, "CurAttackSpeed", out.mon_atk_speed);
        ApplyProp(pattr, "AttributeCollection", out.attr_collection_off);
    }

    // Live-verify BoneArray on LocalPawn->Mesh (UE5 double FTransform)
    if (IsValidPtr(pc) && out.pc_ack_pawn.val && out.char_mesh.val) {
        uint64_t lp = 0, mesh = 0;
        if (cli.Read<uint64_t>(pc + out.pc_ack_pawn.val, lp) && IsValidPtr(lp) &&
            cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp) + out.char_mesh.val, mesh) && IsValidPtr(mesh)) {
            mesh = byte_mem::Client::UntagUserPtr(mesh);
            std::vector<uint8_t> mb(0xC00, 0U);
            for (size_t mo = 0; mo < mb.size(); mo += 0x400) cli.ReadRaw(mesh + mo, mb.data() + mo, 0x400);
            for (uint32_t mo = 0x600U; mo + 0x20U <= static_cast<uint32_t>(mb.size()); mo += 8U) {
                uint64_t d0 = 0, d1 = 0; int32_t c0 = 0, m0 = 0, c1 = 0, m1 = 0;
                std::memcpy(&d0, mb.data() + mo, 8); std::memcpy(&c0, mb.data() + mo + 8, 4); std::memcpy(&m0, mb.data() + mo + 12, 4);
                std::memcpy(&d1, mb.data() + mo + 16, 8); std::memcpy(&c1, mb.data() + mo + 24, 4); std::memcpy(&m1, mb.data() + mo + 28, 4);
                if (IsValidPtr(d0) && IsValidPtr(d1) && c0 >= 25 && c0 <= 600 && c0 == c1 && m0 >= c0 && m1 >= c1) {
                    double b0[8] = {};
                    if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(d0), b0, sizeof(b0))) {
                        const double qn = b0[0]*b0[0] + b0[1]*b0[1] + b0[2]*b0[2] + b0[3]*b0[3];
                        if (std::isfinite(qn) && std::fabs(qn - 1.0) < 0.15) {
                            out.mesh_bone_array = { mo, true, "USkinnedMeshComponent::BoneArray (Live)" };
                            break;
                        }
                    }
                }
            }
        }
    }

    // Verify Level::Actors dynamically on live PersistentLevel
    if (IsValidPtr(plevel)) {
        uint8_t lbuf[0x140] = {};
        if (cli.ReadRaw(plevel, lbuf, sizeof(lbuf))) {
            for (uint32_t ao : {0xA0U, 0x98U, 0xA8U, 0xB0U, 0x90U}) {
                uint64_t ad = 0; int32_t ac = 0, am = 0;
                std::memcpy(&ad, lbuf + ao, 8); std::memcpy(&ac, lbuf + ao + 8, 4); std::memcpy(&am, lbuf + ao + 12, 4);
                if (IsHeapPtr(ad, ue5.base, ue5.bss_end) && ac >= 5 && ac <= 65536 && am >= ac) {
                    out.level_actors = { ao, true, "ULevel::Actors" }; break;
                }
            }
        }
    }

    // Resolve EArashiAttribute enum indices dynamically
    if (IsValidPtr(arashi_enum_obj)) {
        std::unordered_map<std::string, uint32_t> emap;
        if (ReadUeEnumMap(cli, fnames, arashi_enum_obj, emap)) {
            out.enum_ok = true;
            auto get_e = [&](const char* k, uint32_t& dst) {
                auto it = emap.find(k);
                if (it != emap.end()) dst = it->second;
            };
            get_e("Attack", out.idx_attack);
            get_e("Defence", out.idx_defence);
            get_e("MaxHealth", out.idx_max_health);
            get_e("AffinityRate", out.idx_affinity_rate);
            get_e("AffinityDamage", out.idx_affinity_dmg);
            get_e("BonusDamage", out.idx_bonus_dmg);
            get_e("PhysicalDamagePercentage", out.idx_phys_dmg_pct);
            get_e("DamagePercentage", out.idx_dmg_pct);
            get_e("DamageResistancePercentage", out.idx_dmg_res_pct);
            get_e("StaminaMax", out.idx_stamina_max);
            get_e("Health", out.idx_health);
            get_e("CombineSkillEnerge", out.idx_combine_en);
            get_e("CombineSkillEnergeTotalMax", out.idx_combine_max);
            get_e("BowEnergy", out.idx_bow_en);
            get_e("HbgNormalBulletNum", out.idx_hbg_bullet);
            get_e("Stamina", out.idx_stamina);
            get_e("SatiationMax", out.idx_satiation_max);
            get_e("Satiation", out.idx_satiation);
            get_e("PetStamina", out.idx_pet_stamina);
            get_e("JetGliderEnergy", out.idx_glider_en);
            get_e("MaxJetGliderEnergy", out.idx_glider_max);
            get_e("CurRage", out.idx_cur_rage);
            get_e("MaxRage", out.idx_max_rage);
            get_e("CurStamina", out.idx_cur_mon_stam);
            get_e("MaxStamina", out.idx_max_mon_stam);
            get_e("PhysiologyDamageRatio", out.idx_phys_dmg_ratio);
            log.Printf("[OK] EArashiAttribute resolved (%zu entries): Atk=%u Def=%u HP=%u/%u Rage=%u/%u Stam=%u/%u\n",
                       emap.size(), out.idx_attack, out.idx_defence, out.idx_health, out.idx_max_health,
                       out.idx_cur_rage, out.idx_max_rage, out.idx_stamina, out.idx_stamina_max);
        }
    }

    const bool core_ok = out.rva_fname_blocks.verified && out.rva_guobj.verified &&
                         out.refl_ok && out.actor_root_comp.verified && out.cam_pov_primary.verified &&
                         (out.rva_gworld.verified || out.live_uworld_found);
    log.Printf("[SUMMARY] Map='%s' CoreVerified=%d (Refl=%d GWorld=%d Enum=%d POV=+0x%llX Attr=+0x%llX)\n",
               out.map_name.c_str(), core_ok ? 1 : 0, out.refl_ok ? 1 : 0,
               out.rva_gworld.verified ? 1 : 0, out.enum_ok ? 1 : 0,
               static_cast<unsigned long long>(out.cam_pov_primary.val),
               static_cast<unsigned long long>(out.attr_collection_off.val));

    int emitted = 0;
    if (!out_hpp.empty() && WriteHeaderHpp(out_hpp, out)) { log.Printf("[EMITTED HPP] %s\n", out_hpp.c_str()); emitted++; }
    if (!out_ini.empty() && WriteOffsetsIni(out_ini, out, core_ok)) { log.Printf("[EMITTED INI] %s\n", out_ini.c_str()); emitted++; }
    return (emitted > 0 && core_ok) ? 0 : 1;
}
