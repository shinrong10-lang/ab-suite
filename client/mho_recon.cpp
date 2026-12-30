// BYTE Engineering — Monster Hunter Outlanders (UE5.5 ARM64) Read-Only Recon & Class Dumper v1.1
// Target  : com.garena.game.mho (libUnreal.so + libanogs.so)
// Strictly 100% READ-ONLY (BYTE_IOC_INFO / BYTE_IOC_READ / BYTE_IOC_BATCH_READ only — zero writes, zero .text patches).
// v1.1 Upgrades (based on live Forest_WP v1.0 dump):
//   - Wide UE5.5 UStruct/FField/FProperty auto-calibrator (handles swapped FField fields, wider offsets, UProperty fallback,
//     and raw UClass("Actor") hex dump if calibration ever misses)
//   - Reflection-independent live pointer scans on PlayerController -> LocalPawn / PlayerCameraManager / PlayerState
//   - Value-signature CameraCachePrivate.POV scanner (UE5.5 double LWC + float32) & LocalPawn RootComponent/RelLoc lock
//   - Follows MHMonsterController_C -> Pawn so even pinyin-named monsters (BP_Xiaozeilong_C, BP_IronHelmcrab_C, bosses) are inspected
//   - Dumps live LocalPawn, PlayerState, Monster, and GAS/AbilitySystem/AttributeSet/Weapon/Damage/PartHP values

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

static std::string ToLowerStr(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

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

struct Vec3d {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct ReflectedProp {
    std::string name;
    std::string type;
    std::string owner_cls;
    uint32_t offset = 0;
    uint8_t byte_mask = 0xFFU;
};

struct ReconState {
    std::string pkg = "com.garena.game.mho";
    std::string mod_name = "libUnreal.so";
    std::string map_name = "unknown";

    uint64_t rva_fname_cur = 0;
    uint64_t rva_fname_blocks = 0;
    uint32_t fname_hdr = 2;
    uint32_t fname_shift = 6;
    uint32_t fname_stride = 2;
    uint8_t  fname_xor = 0;

    uint64_t rva_guobj = 0;
    uint32_t uobj_chunk_sz = 65536;
    uint32_t uobj_stride = 24;
    uint64_t uobj_cls = 0x10;
    uint64_t uobj_name = 0x20;
    uint64_t uobj_outer = 0x18;

    uint64_t rva_gworld = 0;
    bool gworld_from_bss = false;
    bool lwc_double = true;

    // Reflection layout (auto-calibrated)
    uint32_t ref_super = 0x40;
    uint32_t ref_child_props = 0x50;
    uint32_t ref_ff_class = 0x08;
    uint32_t ref_ff_cls_name = 0x00;
    uint32_t ref_ff_next = 0x20;
    uint32_t ref_ff_name = 0x28;
    uint32_t ref_fp_offset = 0x4C;
    uint32_t ref_fp_bool_mask = 0x7A;
    bool refl_is_uprop = false;
    bool refl_ok = false;

    uint64_t world_persistent_lvl = 0x30;
    uint64_t world_levels = 0x188;
    uint64_t world_game_state = 0x170;
    uint64_t world_owning_gi = 0x1F8;
    uint64_t level_actors = 0xA0;
    uint64_t gi_local_players = 0x38;
    uint64_t lp_player_controller = 0x30;
    uint64_t pc_ack_pawn = 0;
    uint64_t pc_cam_mgr = 0;
    uint64_t pc_player_state = 0;
    uint64_t cam_pov_primary = 0;
    uint64_t cam_pov_fallback = 0;
    uint64_t pov_fov_off = 0x30;
    uint64_t actor_root_comp = 0;
    uint64_t scene_rel_loc = 0;
    uint64_t scene_rel_rot = 0;
    uint64_t char_mesh = 0;
    uint64_t gs_player_array = 0;
    uint64_t ps_pawn = 0;
    uint64_t ps_name = 0;
    uint64_t skm_asset = 0;
};

// ============================================================================
// /proc/<pid>/maps + ELF64 PT_LOAD .bss Vault Resolver
// ============================================================================
struct MapSegment {
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t file_off = 0;
    std::string perms;
    std::string path;

    bool IsWritable() const { return perms.size() >= 2 && perms[1] == 'w'; }
    bool IsExec() const { return perms.size() >= 3 && perms[2] == 'x'; }
    uint64_t Size() const { return (end > start) ? (end - start) : 0; }
};

struct ModuleCluster {
    uint64_t base = 0;
    uint64_t file_end = 0;
    uint64_t bss_end = 0;
    bool has_exec = false;
    bool has_off0 = false;
    std::vector<MapSegment> writable_segs;
};

static bool PathEndsWithModule(const std::string& path, const std::string& mod_name) {
    if (path.size() < mod_name.size()) return false;
    if (path == mod_name) return true;
    const size_t pos = path.size() - mod_name.size();
    return path[pos - 1] == '/' && path.compare(pos, mod_name.size(), mod_name) == 0;
}

static bool ParseMapsLine(const std::string& line, MapSegment& out) {
    std::istringstream iss(line);
    std::string rng, perms, off_s, dev, ino;
    if (!(iss >> rng >> perms >> off_s >> dev >> ino)) return false;
    const size_t dash = rng.find('-');
    if (dash == std::string::npos) return false;
    out.start = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
    out.end = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
    out.perms = perms;
    out.file_off = std::strtoull(off_s.c_str(), nullptr, 16);
    std::string rest;
    std::getline(iss, rest);
    const size_t first = rest.find_first_not_of(" \t\r\n");
    if (first != std::string::npos) {
        const size_t last = rest.find_last_not_of(" \t\r\n");
        out.path = rest.substr(first, last - first + 1);
    } else {
        out.path.clear();
    }
    return out.end > out.start;
}

static std::vector<MapSegment> ReadProcMaps(int32_t pid) {
    std::vector<MapSegment> segs;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return segs;
    std::string line;
    while (std::getline(f, line)) {
        MapSegment seg;
        if (ParseMapsLine(line, seg)) segs.push_back(std::move(seg));
    }
    return segs;
}

static bool ResolveRealModuleCluster(const std::vector<MapSegment>& all_maps,
                                     const std::string& mod_name,
                                     ModuleCluster& out_real,
                                     DualLog& log) {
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
        const uint64_t span = mc.file_end - mc.base;
        log.Printf("  [Cluster] 0x%016llx-0x%016llx (%.2f MB) exec=%d off0=%d rw_segs=%zu\n",
                   static_cast<unsigned long long>(mc.base),
                   static_cast<unsigned long long>(mc.file_end),
                   static_cast<double>(span) / 1048576.0,
                   mc.has_exec ? 1 : 0, mc.has_off0 ? 1 : 0, mc.writable_segs.size());
        if (!mc.has_exec) continue;
        const uint64_t score = span + (mc.has_off0 ? (1ULL << 40) : 0ULL);
        if (score > best_score) {
            best_score = score;
            out_real = std::move(mc);
        }
    }
    return out_real.base != 0;
}

static void AttachElfPtLoadBss(const byte_mem::Client& cli,
                               const std::vector<MapSegment>& all_maps,
                               uint32_t page_size,
                               ModuleCluster& mc,
                               DualLog& log) {
    bool attached_any = false;
    Elf64_Ehdr ehdr{};
    const bool ehdr_ok = (cli.Read<Elf64_Ehdr>(mc.base, ehdr) ||
                          cli.ReadTextPatch(mc.base, &ehdr, sizeof(ehdr))) &&
                         std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0 &&
                         ehdr.e_ident[EI_CLASS] == ELFCLASS64 &&
                         ehdr.e_phnum > 0 && ehdr.e_phnum <= 32 &&
                         ehdr.e_phentsize == sizeof(Elf64_Phdr);

    if (ehdr_ok) {
        std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
        const uint32_t pbytes = static_cast<uint32_t>(phdrs.size() * sizeof(Elf64_Phdr));
        if (cli.ReadRaw(mc.base + ehdr.e_phoff, phdrs.data(), pbytes) ||
            cli.ReadTextPatch(mc.base + ehdr.e_phoff, phdrs.data(), pbytes)) {
            const uint64_t pg = (page_size >= 4096U) ? static_cast<uint64_t>(page_size) : 4096ULL;
            const uint64_t mask = pg - 1ULL;
            for (size_t i = 0; i < phdrs.size(); ++i) {
                const auto& ph = phdrs[i];
                if (ph.p_type != PT_LOAD || ph.p_memsz <= ph.p_filesz) continue;
                const uint64_t s = (mc.base + ph.p_vaddr + ph.p_filesz + mask) & ~mask;
                const uint64_t e = (mc.base + ph.p_vaddr + ph.p_memsz + mask) & ~mask;
                if (e <= s || (e - s) > (192ULL << 20)) continue;
                bool covered = false;
                for (const auto& ex : mc.writable_segs) {
                    if (ex.start <= s && ex.end >= e) { covered = true; break; }
                }
                if (!covered) {
                    mc.writable_segs.push_back(MapSegment{ s, e, 0, "rw-p", "[elf:PT_LOAD.bss]" });
                    if (e > mc.bss_end) mc.bss_end = e;
                    attached_any = true;
                    log.Printf("  [ELF .bss] PT_LOAD[%zu]: 0x%016llx - 0x%016llx (%.2f MB)\n",
                               i, static_cast<unsigned long long>(s), static_cast<unsigned long long>(e),
                               static_cast<double>(e - s) / 1048576.0);
                }
            }
        }
    }

    if (!attached_any) {
        uint64_t cursor = mc.file_end;
        uint64_t added = 0;
        for (const auto& m : all_maps) {
            if (m.start < cursor) continue;
            if ((m.start - cursor) > (256ULL << 10)) break;
            if (!m.IsWritable() || m.IsExec()) break;
            const bool is_bss = m.path.empty() || m.path == "[anon]" || m.path.find("[anon:.bss") == 0;
            if (!is_bss) break;
            if (added + m.Size() > (192ULL << 20)) break;
            mc.writable_segs.push_back(MapSegment{ m.start, m.end, 0, m.perms, "[maps:anon.bss]" });
            cursor = m.end;
            if (m.end > mc.bss_end) mc.bss_end = m.end;
            added += m.Size();
        }
    }
}

struct MemoryRegionBuf {
    uint64_t start = 0;
    uint64_t size = 0;
    std::vector<uint8_t> data;
    std::vector<uint8_t> page_valid;
    uint32_t page_size = 4096;
    uint32_t resident = 0;
};

static bool ReadRegionPageSafe(const byte_mem::Client& cli, uint64_t start, uint64_t size,
                               uint32_t page_size, MemoryRegionBuf& out) {
    out = {};
    out.start = start;
    out.size = size;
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

// ============================================================================
// UE5.5 FNamePool Discovery & Resolver
// ============================================================================
class DynamicFNameResolver {
public:
    bool Ready() const { return ready_; }

    bool Discover(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                  uint64_t mod_base, uint64_t mod_end, ReconState& st) {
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
                    const uint32_t max_blk = (pass == 0) ? 8192U : 16384U;
                    if (cur_blk < 1U || cur_blk > max_blk || cur_cur > 0x100000U) continue;
                    if (cur_blk == 1U && cur_cur == 0U) continue;

                    const size_t base_delta = ((off & 7U) == 0U) ? 8U : 12U;
                    const size_t deltas[2] = { base_delta, base_delta + 8U };
                    for (size_t di = 0; di < (pass == 0 ? 1U : 2U); ++di) {
                        const size_t blk_delta = deltas[di];
                        if (off + blk_delta + 16U > reg.size) continue;
                        uint64_t b0 = 0, b1 = 0, b2 = 0;
                        std::memcpy(&b0, reg.data.data() + off + blk_delta + 0, 8);
                        std::memcpy(&b1, reg.data.data() + off + blk_delta + 8, 8);
                        if (!IsHeapPtr(b0, mod_base, mod_end) || !IsHeapPtr(b1, mod_base, mod_end) || b0 == b1) continue;
                        if (cur_blk >= 2U) {
                            if (off + blk_delta + 24U > reg.size) continue;
                            std::memcpy(&b2, reg.data.data() + off + blk_delta + 16, 8);
                            if (!IsHeapPtr(b2, mod_base, mod_end) || b1 == b2) continue;
                        }
                        if (pass == 0) {
                            const size_t after = off + blk_delta + static_cast<size_t>(cur_blk + 1U) * 8U;
                            if (after + 8U <= reg.size) {
                                uint64_t z = 0; std::memcpy(&z, reg.data.data() + after, 8);
                                if (z != 0ULL) continue;
                            }
                        }

                        uint8_t sample[256] = {};
                        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(b0), sample, sizeof(sample))) continue;

                        auto try_calibrate = [&](uint8_t xk, uint32_t hdr_sz, const uint8_t* dec, int base_sc) {
                            size_t pos_none = 0, pos_bp = 0;
                            if (!ContainsBytes(dec, 64, "None", &pos_none) || pos_none != hdr_sz) return;
                            const bool has_bp = ContainsBytes(dec, 256, "ByteProperty", &pos_bp);
                            const bool has_ip = ContainsBytes(dec, 256, "IntProperty");
                            const bool has_fp = ContainsBytes(dec, 256, "FloatProperty");
                            if (!has_bp && !has_ip && !has_fp) return;

                            uint16_t h0 = 0; std::memcpy(&h0, sample, 2);
                            uint32_t best_sh = 6U;
                            bool sh_ok = false;
                            for (uint32_t sh : {6U, 1U, 2U, 5U}) {
                                if (((h0 >> sh) & 0x3FFU) == 4U) {
                                    best_sh = sh; sh_ok = true;
                                    if (has_bp && pos_bp >= hdr_sz) {
                                        uint16_t hb = 0; std::memcpy(&hb, sample + pos_bp - hdr_sz, 2);
                                        if (((hb >> sh) & 0x3FFU) == 12U) break;
                                    } else break;
                                }
                            }
                            uint32_t best_st = 2U;
                            if (has_bp && pos_bp >= hdr_sz) {
                                const size_t e1 = pos_bp - hdr_sz;
                                if (e1 == 8U || (e1 % 4U == 0U && hdr_sz == 4U)) best_st = 4U;
                            }
                            const int sc = base_sc + (sh_ok ? 20 : 0) + (has_bp ? 10 : 0) + (has_ip ? 10 : 0) + (has_fp ? 10 : 0);
                            if (sc > best_score) {
                                best_score = sc;
                                blocks_va_ = reg.start + off + blk_delta;
                                cur_block_ = cur_blk;
                                hdr_bytes_ = hdr_sz;
                                len_shift_ = best_sh;
                                stride_ = best_st;
                                xor_key_ = xk;
                                ready_ = true;
                                st.rva_fname_cur = (reg.start + off) - mod_base;
                                st.rva_fname_blocks = blocks_va_ - mod_base;
                                st.fname_hdr = hdr_sz;
                                st.fname_shift = best_sh;
                                st.fname_stride = best_st;
                                st.fname_xor = xk;
                            }
                        };

                        for (uint32_t hsz : {2U, 4U}) {
                            if (sample[hsz] == 'N' && sample[hsz + 1] == 'o' && sample[hsz + 2] == 'n' && sample[hsz + 3] == 'e') {
                                try_calibrate(0U, hsz, sample, 150);
                            }
                        }
                        if (best_score < 160) {
                            for (uint32_t hsz : {2U, 4U}) {
                                const uint8_t k = static_cast<uint8_t>(sample[hsz] ^ 'N');
                                if (k == 0U) continue;
                                if ((sample[hsz + 1] ^ k) == 'o' && (sample[hsz + 2] ^ k) == 'n' && (sample[hsz + 3] ^ k) == 'e') {
                                    uint8_t dec[256];
                                    for (size_t i = 0; i < sizeof(dec); ++i) dec[i] = static_cast<uint8_t>(sample[i] ^ k);
                                    try_calibrate(k, hsz, dec, 130);
                                }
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
        if (bit != blocks_.end()) {
            bptr = bit->second;
        } else {
            for (int tries = 0; tries < 4; ++tries) {
                uint64_t raw_b = 0;
                if (cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, raw_b) && IsValidPtr(raw_b)) {
                    bptr = byte_mem::Client::UntagUserPtr(raw_b);
                    break;
                }
                usleep(1000);
            }
            if (!IsValidPtr(bptr)) return "";
            blocks_[blk] = bptr;
        }

        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0; std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> len_shift_);
        if (len == 0 || len > 128U) return "";

        std::string out;
        out.reserve(len);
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
    uint32_t cur_block_ = 0;
    uint32_t hdr_bytes_ = 2;
    uint32_t len_shift_ = 6;
    uint32_t stride_ = 2;
    uint8_t xor_key_ = 0;
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> cache_;
};

// ============================================================================
// GUObjectArray + UObject Helpers
// ============================================================================
struct GObjMeta {
    uint64_t objs_va = 0;
    uint64_t objs_ptr = 0;
    int32_t num_el = 0;
    int32_t num_ch = 0;
    uint32_t chunk_sz = 65536;
    uint32_t stride = 24;
};

static std::string ObjName(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                           uint64_t obj, uint64_t name_off) {
    if (!IsValidPtr(obj)) return "";
    uint32_t fidx = 0;
    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(obj) + name_off, fidx)) return "";
    return fn.Get(cli, fidx);
}

static uint64_t ObjClass(const byte_mem::Client& cli, uint64_t obj, uint64_t cls_off) {
    if (!IsValidPtr(obj)) return 0ULL;
    uint64_t cls = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(obj) + cls_off, cls)) return 0ULL;
    cls = byte_mem::Client::UntagUserPtr(cls);
    return IsValidPtr(cls) ? cls : 0ULL;
}

static bool DiscoverGUObjectArray(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                                  uint64_t mod_base, uint64_t mod_end,
                                  GObjMeta& meta, ReconState& st) {
    for (const auto& reg : regs) {
        if (reg.size < 0x40) continue;
        for (size_t off = 0; off + 32 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }

            uint64_t objs = 0; std::memcpy(&objs, reg.data.data() + off, 8);
            if (!IsHeapPtr(objs, mod_base, mod_end)) continue;

            for (int variant = 0; variant < 2; ++variant) {
                const size_t i32_off = (variant == 0) ? 16U : 8U;
                if (off + i32_off + 16U > reg.size) continue;
                if (variant == 0) {
                    uint64_t pa = 0; std::memcpy(&pa, reg.data.data() + off + 8, 8);
                    if (pa != 0ULL && !IsHeapPtr(pa, mod_base, mod_end)) continue;
                }
                int32_t f0 = 0, f1 = 0, f2 = 0, f3 = 0;
                std::memcpy(&f0, reg.data.data() + off + i32_off + 0, 4);
                std::memcpy(&f1, reg.data.data() + off + i32_off + 4, 4);
                std::memcpy(&f2, reg.data.data() + off + i32_off + 8, 4);
                std::memcpy(&f3, reg.data.data() + off + i32_off + 12, 4);
                int32_t me = f0, ne = f1, mc = f2, nc = f3;
                if (!(me >= 16384 && me <= 16777216 && ne >= 4096 && ne <= me && mc >= 1 && mc <= 2048 && nc >= 1 && nc <= mc)) {
                    me = f1; ne = f0; mc = f3; nc = f2;
                    if (!(me >= 16384 && me <= 16777216 && ne >= 4096 && ne <= me && mc >= 1 && mc <= 2048 && nc >= 1 && nc <= mc)) {
                        continue;
                    }
                }
                uint32_t csz_found = 0;
                for (uint32_t csz : {65536U, 16384U, 32768U, 131072U}) {
                    const int32_t emc = static_cast<int32_t>((static_cast<uint64_t>(me) + csz - 1U) / csz);
                    const int32_t enc = static_cast<int32_t>((static_cast<uint64_t>(ne) + csz - 1U) / csz);
                    if (std::abs(mc - emc) <= 1 && std::abs(nc - enc) <= 1) { csz_found = csz; break; }
                }
                if (!csz_found) continue;

                uint64_t chunks[4] = {};
                const uint32_t check_n = static_cast<uint32_t>(std::min<int32_t>(nc, 4));
                if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(objs), chunks, check_n * 8U)) continue;
                bool ok = true;
                for (uint32_t k = 0; k < check_n; ++k) if (!IsHeapPtr(chunks[k], mod_base, mod_end)) ok = false;
                if (!ok) continue;

                uint8_t c0[256] = {};
                if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(chunks[0]), c0, sizeof(c0))) continue;
                auto score_st = [&](uint32_t strd) {
                    int g = 0;
                    for (uint32_t k = 0; k < 8 && (k * strd + 8U) <= sizeof(c0); ++k) {
                        uint64_t o = 0; std::memcpy(&o, c0 + k * strd, 8);
                        if (IsHeapPtr(o, mod_base, mod_end)) g++;
                    }
                    return g;
                };
                uint32_t best_st = 24U;
                int best_sc = score_st(24U);
                for (uint32_t strd : {16U, 32U}) {
                    const int sc = score_st(strd);
                    if (sc > best_sc) { best_sc = sc; best_st = strd; }
                }
                if (best_sc < 3) continue;

                meta.objs_va = reg.start + off;
                meta.objs_ptr = byte_mem::Client::UntagUserPtr(objs);
                meta.num_el = ne;
                meta.num_ch = nc;
                meta.chunk_sz = csz_found;
                meta.stride = best_st;

                st.rva_guobj = meta.objs_va - mod_base;
                st.uobj_chunk_sz = csz_found;
                st.uobj_stride = best_st;
                return true;
            }
        }
    }
    return false;
}

static bool CalibrateUObjectHeader(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                   const GObjMeta& gobj, ReconState& st, DualLog& log) {
    uint64_t ch0 = 0;
    if (!cli.Read<uint64_t>(gobj.objs_ptr, ch0) || !IsValidPtr(ch0)) return false;
    ch0 = byte_mem::Client::UntagUserPtr(ch0);

    std::vector<uint8_t> raw(static_cast<size_t>(64) * gobj.stride, 0U);
    if (!cli.ReadRaw(ch0, raw.data(), static_cast<uint32_t>(raw.size()))) return false;
    std::vector<uint64_t> objs;
    for (int i = 0; i < 64; ++i) {
        uint64_t o = 0; std::memcpy(&o, raw.data() + static_cast<size_t>(i) * gobj.stride, 8);
        o = byte_mem::Client::UntagUserPtr(o);
        if (IsValidPtr(o)) objs.push_back(o);
    }
    if (objs.size() < 8U) return false;

    const std::pair<uint64_t, uint64_t> pairs[] = {
        {0x10ULL, 0x18ULL}, {0x08ULL, 0x10ULL}, {0x10ULL, 0x20ULL}, {0x18ULL, 0x20ULL}, {0x18ULL, 0x28ULL}
    };
    int best_hits = 0;
    uint64_t best_cls = 0x10ULL, best_name = 0x18ULL;
    for (const auto& pr : pairs) {
        int hits = 0;
        for (size_t i = 0; i < std::min<size_t>(objs.size(), 32U); ++i) {
            const uint64_t cp = ObjClass(cli, objs[i], pr.first);
            if (!IsValidPtr(cp)) continue;
            const std::string cnm = ObjName(cli, fn, cp, pr.second);
            if (cnm == "Class" || cnm == "Package" || cnm == "ScriptStruct" || cnm == "Function" || cnm == "Object") hits++;
        }
        if (hits > best_hits) { best_hits = hits; best_cls = pr.first; best_name = pr.second; }
    }
    if (best_hits < 3) return false;

    uint64_t best_outer = 0x20ULL;
    int best_oh = 0;
    for (uint64_t oo : {0x20ULL, 0x28ULL, 0x18ULL, 0x30ULL}) {
        if (oo == best_cls || oo == best_name) continue;
        int oh = 0;
        for (size_t i = 0; i < std::min<size_t>(objs.size(), 32U); ++i) {
            uint64_t op = 0;
            if (!cli.Read<uint64_t>(objs[i] + oo, op) || !IsValidPtr(op)) continue;
            const uint64_t oc = ObjClass(cli, op, best_cls);
            if (!IsValidPtr(oc)) continue;
            const std::string ocn = ObjName(cli, fn, oc, best_name);
            if (ocn == "Package" || ocn == "Class") oh++;
        }
        if (oh > best_oh) { best_oh = oh; best_outer = oo; }
    }
    st.uobj_cls = best_cls;
    st.uobj_name = best_name;
    st.uobj_outer = best_outer;
    log.Printf("[OK] UObject Layout: Class=+0x%llX Name=+0x%llX Outer=+0x%llX (hits=%d/%d)\n",
               static_cast<unsigned long long>(best_cls),
               static_cast<unsigned long long>(best_name),
               static_cast<unsigned long long>(best_outer), best_hits, best_oh);
    return true;
}

static bool ReadChunkStrideAligned(const byte_mem::Client& cli, uint64_t chunk_ptr,
                                   int32_t in_chunk, uint32_t stride, uint32_t page_size,
                                   std::vector<uint64_t>& out_objs) {
    out_objs.clear();
    if (!IsValidPtr(chunk_ptr) || in_chunk <= 0 || stride < 16U || stride > 64U) return false;
    const uint64_t total_bytes = static_cast<uint64_t>(in_chunk) * stride;
    MemoryRegionBuf buf;
    if (!ReadRegionPageSafe(cli, byte_mem::Client::UntagUserPtr(chunk_ptr), total_bytes, page_size, buf)) return false;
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

// ============================================================================
// Live UWorld / Controller / Camera / Pawn Discovery (UE5.5 LWC + Float)
// ============================================================================
struct LiveWorldCtx {
    uint64_t gworld = 0;
    uint64_t level = 0;
    uint64_t game_state = 0;
    uint64_t pc = 0;
    uint64_t local_ps = 0;
    uint64_t local_pawn = 0;
    uint64_t local_root = 0;
    uint64_t cam_mgr = 0;
    Vec3d cam_loc{};
    Vec3d cam_rot{};
    float cam_fov = 0.0f;
    bool cam_valid = false;
    Vec3d local_pos{};
    bool has_local_pos = false;
};

static int ScoreAndInspectWorld(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                uint64_t w, uint64_t mod_base, uint64_t mod_end,
                                ReconState& st, LiveWorldCtx& out_ctx) {
    uint8_t wbuf[0x280] = {};
    if (!cli.ReadRaw(w, wbuf, sizeof(wbuf))) return 0;
    int sc = 100;
    uint64_t lvl_found = 0, gs_found = 0, pc_found = 0;
    uint32_t lvl_off = 0, act_off = 0, gs_off = 0, gi_off = 0, lp_off = 0, pc_off = 0;

    for (uint32_t lo : {0x30U, 0x38U, 0x28U, 0x40U}) {
        uint64_t lvl = 0; std::memcpy(&lvl, wbuf + lo, 8);
        if (!IsHeapPtr(lvl, mod_base, mod_end)) continue;
        lvl = byte_mem::Client::UntagUserPtr(lvl);
        if (ObjName(cli, fn, ObjClass(cli, lvl, st.uobj_cls), st.uobj_name) == "Level") {
            lvl_off = lo; lvl_found = lvl; sc += 100;
            uint8_t lbuf[0x160] = {};
            if (cli.ReadRaw(lvl, lbuf, sizeof(lbuf))) {
                auto try_ao = [&](uint32_t ao) -> bool {
                    if (ao + 16U > sizeof(lbuf)) return false;
                    uint64_t ad = 0; int32_t ac = 0, am = 0;
                    std::memcpy(&ad, lbuf + ao, 8);
                    std::memcpy(&ac, lbuf + ao + 8, 4);
                    std::memcpy(&am, lbuf + ao + 12, 4);
                    if (!IsHeapPtr(ad, mod_base, mod_end) || ac < 3 || ac > 65536 || am < ac || am > 131072) return false;
                    uint64_t sa[8] = {};
                    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(ad), sa, sizeof(sa))) return false;
                    int vo = 0;
                    for (uint64_t p : sa) if (IsHeapPtr(p, mod_base, mod_end)) vo++;
                    return vo >= 2;
                };
                for (uint32_t ao : {0xA0U, 0x98U, 0xA8U, 0xB0U, 0x90U, 0x88U, 0xB8U, 0xC0U}) {
                    if (try_ao(ao)) { act_off = ao; sc += 100; break; }
                }
                if (!act_off) {
                    for (uint32_t ao = 0x70U; ao <= 0x140U; ao += 8U) {
                        if (try_ao(ao)) { act_off = ao; sc += 100; break; }
                    }
                }
            }
            break;
        }
    }

    for (uint32_t off = 0x100U; off <= 0x260U; off += 8U) {
        uint64_t p = 0; std::memcpy(&p, wbuf + off, 8);
        if (!IsHeapPtr(p, mod_base, mod_end)) continue;
        p = byte_mem::Client::UntagUserPtr(p);
        const std::string pcls = ObjName(cli, fn, ObjClass(cli, p, st.uobj_cls), st.uobj_name);
        if (!gs_off && pcls.find("GameState") != std::string::npos) { gs_off = off; gs_found = p; sc += 40; }
        if (!gi_off && pcls.find("GameInstance") != std::string::npos) {
            gi_off = off; sc += 80;
            uint8_t gbuf[0x80] = {};
            if (cli.ReadRaw(p, gbuf, sizeof(gbuf))) {
                for (uint32_t lpo : {0x38U, 0x40U, 0x30U, 0x48U, 0x50U}) {
                    uint64_t arr = 0; int32_t cnt = 0, mx = 0;
                    std::memcpy(&arr, gbuf + lpo, 8);
                    std::memcpy(&cnt, gbuf + lpo + 8, 4);
                    std::memcpy(&mx, gbuf + lpo + 12, 4);
                    if (cnt == 1 && mx >= 1 && mx <= 16 && IsHeapPtr(arr, mod_base, mod_end)) {
                        uint64_t lp0 = 0;
                        if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(arr), lp0) && IsHeapPtr(lp0, mod_base, mod_end)) {
                            lp0 = byte_mem::Client::UntagUserPtr(lp0);
                            for (uint32_t pco : {0x30U, 0x38U, 0x28U, 0x40U}) {
                                uint64_t pc = 0;
                                if (cli.Read<uint64_t>(lp0 + pco, pc) && IsHeapPtr(pc, mod_base, mod_end)) {
                                    pc = byte_mem::Client::UntagUserPtr(pc);
                                    if (ObjName(cli, fn, ObjClass(cli, pc, st.uobj_cls), st.uobj_name).find("Controller") != std::string::npos) {
                                        lp_off = lpo; pc_off = pco; pc_found = pc; sc += 120; break;
                                    }
                                }
                            }
                        }
                    }
                    if (pc_found) break;
                }
            }
        }
    }

    if (sc >= 300) {
        out_ctx.gworld = w;
        out_ctx.level = lvl_found;
        out_ctx.game_state = gs_found;
        out_ctx.pc = pc_found;
        st.map_name = ObjName(cli, fn, w, st.uobj_name);
        if (lvl_off) st.world_persistent_lvl = lvl_off;
        if (act_off) st.level_actors = act_off;
        if (gs_off)  st.world_game_state = gs_off;
        if (gi_off)  st.world_owning_gi = gi_off;
        if (lp_off)  st.gi_local_players = lp_off;
        if (pc_off)  st.lp_player_controller = pc_off;
        if (lvl_found) {
            for (uint32_t loff = 0x100U; loff <= 0x260U; loff += 8U) {
                uint64_t ld = 0; int32_t lc = 0, lm = 0;
                std::memcpy(&ld, wbuf + loff, 8);
                std::memcpy(&lc, wbuf + loff + 8, 4);
                std::memcpy(&lm, wbuf + loff + 12, 4);
                if (IsHeapPtr(ld, mod_base, mod_end) && lc >= 1 && lc <= 512 && lm >= lc && lm <= 2048) {
                    uint64_t l0 = 0;
                    if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(ld), l0) &&
                        byte_mem::Client::UntagUserPtr(l0) == lvl_found) {
                        st.world_levels = loff; break;
                    }
                }
            }
        }
    }
    return sc;
}

static void DiscoverGWorld(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                           const std::vector<MemoryRegionBuf>& regs,
                           uint64_t mod_base, uint64_t mod_file_end, uint64_t mod_end,
                           ReconState& st, LiveWorldCtx& ctx) {
    std::unordered_map<uint64_t, uint64_t> ptr_to_slot;
    for (const auto& reg : regs) {
        for (size_t off = 0; off + 8 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }
            uint64_t val = 0; std::memcpy(&val, reg.data.data() + off, 8);
            if (!IsHeapPtr(val, mod_base, mod_end)) continue;
            const uint64_t u = byte_mem::Client::UntagUserPtr(val);
            const uint64_t slot = reg.start + off;
            auto it = ptr_to_slot.find(u);
            if (it == ptr_to_slot.end() || slot < it->second) ptr_to_slot[u] = slot;
        }
    }

    std::vector<uint64_t> uniq;
    uniq.reserve(ptr_to_slot.size());
    for (const auto& kv : ptr_to_slot) uniq.push_back(kv.first);

    struct RawHdr { uint8_t b[0x38]; };
    std::vector<RawHdr> hbuf(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    int best_sc = 0;
    for (size_t base = 0; base < uniq.size(); base += BYTE_MAX_BATCH_OPS) {
        const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, uniq.size() - base);
        batch.clear();
        for (size_t i = 0; i < n; ++i) {
            hbuf[i] = {};
            byte_batch_item it{};
            it.target_addr = uniq[base + i];
            it.user_buf = reinterpret_cast<uint64_t>(&hbuf[i]);
            it.size = sizeof(RawHdr);
            batch.push_back(it);
        }
        if (!cli.BatchRead(batch)) continue;
        for (size_t i = 0; i < n; ++i) {
            if (batch[i].status != 0) continue;
            uint64_t vtbl = 0, cls = 0;
            std::memcpy(&vtbl, hbuf[i].b + 0, 8);
            std::memcpy(&cls, hbuf[i].b + st.uobj_cls, 8);
            if (!IsModPtr(vtbl, mod_base, mod_file_end)) continue;
            if (!IsHeapPtr(cls, mod_base, mod_end)) continue;
            if (ObjName(cli, fn, byte_mem::Client::UntagUserPtr(cls), st.uobj_name) != "World") continue;

            LiveWorldCtx cand{};
            ReconState tmp_st = st;
            const int sc = ScoreAndInspectWorld(cli, fn, uniq[base + i], mod_base, mod_end, tmp_st, cand);
            if (sc > best_sc && cand.gworld != 0) {
                best_sc = sc;
                st = tmp_st;
                st.rva_gworld = ptr_to_slot[uniq[base + i]] - mod_base;
                st.gworld_from_bss = true;
                ctx = cand;
            }
        }
    }
}

// ============================================================================
// Wide Self-Calibrating UE5.5 Reflection Engine (with Raw Fallback Diagnostics)
// ============================================================================
static bool CalibrateUe5Reflection(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                   uint64_t cls_actor, uint64_t mod_base, uint64_t mod_end,
                                   ReconState& st, DualLog& log) {
    uint8_t abuf[0xC0] = {};
    if (!cli.ReadRaw(cls_actor, abuf, sizeof(abuf))) return false;

    // 1. Find UStruct::SuperStruct (ptr whose ObjName == "Object")
    bool found_super = false;
    for (uint32_t soff = 0x28U; soff + 8U <= sizeof(abuf); soff += 8U) {
        uint64_t p = 0; std::memcpy(&p, abuf + soff, 8);
        if (!IsHeapPtr(p, mod_base, mod_end)) continue;
        if (ObjName(cli, fn, byte_mem::Client::UntagUserPtr(p), st.uobj_name) == "Object") {
            st.ref_super = soff;
            found_super = true;
            break;
        }
    }

    // 2. Scan ALL valid heap pointers in UClass("Actor") +0x28..+0xB8 for ChildProperties (FField* OR UField*)
    static const std::set<std::string> kActorProps = {
        "RootComponent", "Owner", "Instigator", "bHidden", "RemoteRole", "Role",
        "CustomTimeDilation", "InputComponent", "PrimaryActorTick", "Children", "Tags"
    };

    for (uint32_t cpo = 0x28U; cpo + 8U <= sizeof(abuf); cpo += 8U) {
        if (found_super && cpo == st.ref_super) continue;
        uint64_t head = 0; std::memcpy(&head, abuf + cpo, 8);
        if (!IsHeapPtr(head, mod_base, mod_end)) continue;
        head = byte_mem::Client::UntagUserPtr(head);

        // Read first node to check if it's a linked list of FField (or UField)
        uint8_t n0[0x90] = {};
        if (!cli.ReadRaw(head, n0, sizeof(n0))) continue;

        for (uint32_t no = 0x08U; no <= 0x40U; no += 8U) {
            uint64_t nxt0 = 0; std::memcpy(&nxt0, n0 + no, 8);
            if (!IsHeapPtr(nxt0, mod_base, mod_end) || byte_mem::Client::UntagUserPtr(nxt0) == head) continue;

            for (uint32_t mo = 0x08U; mo <= 0x48U; mo += 4U) {
                if (mo == no || mo == no + 4U) continue;
                uint64_t cur = head;
                std::set<uint64_t> seen;
                int valid_names = 0;
                int actor_hits = 0;
                uint64_t root_node = 0;
                uint64_t owner_node = 0;
                uint64_t bhid_node = 0;

                for (int step = 0; step < 512 && IsHeapPtr(cur, mod_base, mod_end) && seen.insert(cur).second; ++step) {
                    uint8_t nb[0x90] = {};
                    if (!cli.ReadRaw(cur, nb, sizeof(nb))) break;
                    uint32_t fi = 0; std::memcpy(&fi, nb + mo, 4);
                    const std::string nm = fn.Get(cli, fi);
                    if (!nm.empty() && nm != "None" && nm.size() <= 64) {
                        valid_names++;
                        if (kActorProps.count(nm)) actor_hits++;
                        if (nm == "RootComponent" && !root_node) root_node = cur;
                        else if (nm == "Owner" && !owner_node) owner_node = cur;
                        else if (nm == "bHidden" && !bhid_node) bhid_node = cur;
                    }
                    uint64_t nxt = 0; std::memcpy(&nxt, nb + no, 8);
                    cur = byte_mem::Client::UntagUserPtr(nxt);
                    if (step >= 12 && valid_names < 3) break;
                }

                if (actor_hits >= 2 && (root_node != 0 || owner_node != 0)) {
                    const uint64_t probe_node = root_node ? root_node : owner_node;
                    uint8_t rb[0x98] = {};
                    uint8_t ob[0x98] = {};
                    cli.ReadRaw(probe_node, rb, sizeof(rb));
                    if (owner_node) cli.ReadRaw(owner_node, ob, sizeof(ob));

                    // Find FProperty::Offset_Internal across 0x30..0x80 (step 4)
                    uint32_t best_oo = 0;
                    for (uint32_t oo = 0x30U; oo <= 0x80U; oo += 4U) {
                        if (oo == no || oo == mo) continue;
                        uint32_t vr = 0; std::memcpy(&vr, rb + oo, 4);
                        if (vr < 0x40U || vr > 0x400U || (vr & 7U) != 0U) continue;
                        if (root_node && owner_node && root_node != owner_node) {
                            uint32_t vo = 0; std::memcpy(&vo, ob + oo, 4);
                            if (vo < 0x40U || vo > 0x400U || (vo & 7U) != 0U || vo == vr) continue;
                        }
                        best_oo = oo;
                        break;
                    }

                    if (best_oo != 0) {
                        st.ref_child_props = cpo;
                        st.ref_ff_next = no;
                        st.ref_ff_name = mo;
                        st.ref_fp_offset = best_oo;
                        st.refl_is_uprop = (mo == static_cast<uint32_t>(st.uobj_name));

                        // Calibrate FField::ClassPrivate (or UObject::ClassPrivate) resolving "ObjectProperty"
                        for (uint32_t co = 0x00U; co <= 0x38U; co += 8U) {
                            if (co == no || co == mo) continue;
                            uint64_t fc = 0; std::memcpy(&fc, rb + co, 8);
                            fc = byte_mem::Client::UntagUserPtr(fc);
                            if (!IsValidPtr(fc)) continue;
                            for (uint32_t cno : {0x00U, 0x08U, static_cast<uint32_t>(st.uobj_name)}) {
                                uint32_t tf = 0;
                                if (cli.Read<uint32_t>(fc + cno, tf) && fn.Get(cli, tf) == "ObjectProperty") {
                                    st.ref_ff_class = co;
                                    st.ref_ff_cls_name = cno;
                                    break;
                                }
                            }
                        }

                        if (bhid_node) {
                            uint8_t bb[0x98] = {};
                            if (cli.ReadRaw(bhid_node, bb, sizeof(bb))) {
                                for (uint32_t bo = 0x60U; bo < 0x90U; ++bo) {
                                    const uint8_t fsz = bb[bo - 2U];
                                    const uint8_t msk = bb[bo];
                                    if (fsz == 1U && msk != 0U && (msk & (msk - 1U)) == 0U) {
                                        st.ref_fp_bool_mask = bo; break;
                                    }
                                }
                            }
                        }

                        if (root_node) {
                            uint32_t rv = 0; std::memcpy(&rv, rb + best_oo, 4);
                            st.actor_root_comp = rv;
                        }
                        st.refl_ok = true;
                        log.Printf("[OK] UE5 Reflection: Super=+0x%X(%d) ChildProps=+0x%X FCls=+0x%X(cn=+0x%X) Next=+0x%X Name=+0x%X Off=+0x%X BoolMask=+0x%X (hits=%d, Root=+0x%llX)\n",
                                   st.ref_super, found_super ? 1 : 0, st.ref_child_props,
                                   st.ref_ff_class, st.ref_ff_cls_name, st.ref_ff_next,
                                   st.ref_ff_name, st.ref_fp_offset, st.ref_fp_bool_mask,
                                   actor_hits, static_cast<unsigned long long>(st.actor_root_comp));
                        return true;
                    }
                }
            }
        }
    }

    // Diagnostic raw dump of UClass("Actor") so we can see exact layout if calibration fails
    log.Printf("[WARN] UE5 Reflection auto-calibration missed. Dumping UClass(Actor) @ 0x%llx (+0x00..+0xB0):\n",
               static_cast<unsigned long long>(cls_actor));
    for (uint32_t o = 0; o + 16U <= sizeof(abuf); o += 16U) {
        uint64_t q0 = 0, q1 = 0;
        std::memcpy(&q0, abuf + o, 8);
        std::memcpy(&q1, abuf + o + 8, 8);
        std::string n0 = IsHeapPtr(q0, mod_base, mod_end) ? ("[" + ObjName(cli, fn, q0, st.uobj_name) + "]") : "";
        std::string n1 = IsHeapPtr(q1, mod_base, mod_end) ? ("[" + ObjName(cli, fn, q1, st.uobj_name) + "]") : "";
        log.Printf("  +0x%02X: %016llx %-18s | %016llx %s\n",
                   o, static_cast<unsigned long long>(q0), n0.c_str(),
                   static_cast<unsigned long long>(q1), n1.c_str());
    }
    return false;
}

static std::vector<ReflectedProp> CollectClassProps(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                                    uint64_t cls_ptr, const ReconState& st,
                                                    bool walk_super = true, int max_depth = 12) {
    std::vector<ReflectedProp> out;
    if (!st.refl_ok) return out;
    std::set<std::string> seen_names;
    std::set<uint64_t> seen_cls;
    uint64_t cur_cls = byte_mem::Client::UntagUserPtr(cls_ptr);

    for (int depth = 0; depth < max_depth && IsValidPtr(cur_cls) && seen_cls.insert(cur_cls).second; ++depth) {
        const std::string owner_nm = ObjName(cli, fn, cur_cls, st.uobj_name);
        if (owner_nm == "Object" || owner_nm.empty()) break;

        uint64_t head = 0;
        if (cli.Read<uint64_t>(cur_cls + st.ref_child_props, head) && IsValidPtr(head)) {
            uint64_t cur = byte_mem::Client::UntagUserPtr(head);
            std::set<uint64_t> seen_f;
            for (int step = 0; step < 1024 && IsValidPtr(cur) && seen_f.insert(cur).second; ++step) {
                uint8_t buf[0x98] = {};
                if (!cli.ReadRaw(cur, buf, sizeof(buf))) break;
                uint64_t fcls = 0, nxt = 0;
                uint32_t fi = 0, poff = 0;
                std::memcpy(&fcls, buf + st.ref_ff_class, 8);
                std::memcpy(&nxt,  buf + st.ref_ff_next, 8);
                std::memcpy(&fi,   buf + st.ref_ff_name, 4);
                std::memcpy(&poff, buf + st.ref_fp_offset, 4);
                const std::string pnm = fn.Get(cli, fi);
                if (!pnm.empty() && pnm != "None" && poff < 0x10000U && seen_names.insert(pnm).second) {
                    ReflectedProp rp{};
                    rp.name = pnm;
                    rp.owner_cls = owner_nm;
                    rp.offset = poff;
                    rp.byte_mask = (buf[st.ref_fp_bool_mask] != 0U) ? buf[st.ref_fp_bool_mask] : 0xFFU;
                    fcls = byte_mem::Client::UntagUserPtr(fcls);
                    if (IsValidPtr(fcls)) {
                        uint32_t tf = 0;
                        if (cli.Read<uint32_t>(fcls + st.ref_ff_cls_name, tf)) rp.type = fn.Get(cli, tf);
                    }
                    out.push_back(std::move(rp));
                }
                cur = byte_mem::Client::UntagUserPtr(nxt);
            }
        }
        if (!walk_super) break;
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur_cls + st.ref_super, sup)) break;
        cur_cls = byte_mem::Client::UntagUserPtr(sup);
    }
    return out;
}

static bool FindPropOff(const std::vector<ReflectedProp>& props, const char* name, uint64_t& out_off) {
    for (const auto& p : props) {
        if (p.name == name) { out_off = p.offset; return true; }
    }
    return false;
}

static bool ProbePovAt(const byte_mem::Client& cli, uint64_t cam_mgr, uint64_t pov_off,
                       bool& out_is_double, Vec3d& out_loc, Vec3d& out_rot, float& out_fov) {
    uint8_t raw[0x38] = {};
    if (!cli.ReadRaw(cam_mgr + pov_off, raw, sizeof(raw))) return false;
    {
        double d[6] = {};
        float fov = 0.0f;
        std::memcpy(d, raw, 48);
        std::memcpy(&fov, raw + 0x30, 4);
        bool fin = std::isfinite(fov);
        for (double v : d) if (!std::isfinite(v)) fin = false;
        const double lmag = std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]);
        if (fin && lmag >= 50.0 && lmag <= 5e8 &&
            std::fabs(d[3]) <= 360.5 && std::fabs(d[4]) <= 360.5 && std::fabs(d[5]) <= 360.5 &&
            fov >= 20.0f && fov <= 140.0f) {
            out_is_double = true;
            out_loc = { d[0], d[1], d[2] };
            out_rot = { d[3], d[4], d[5] };
            out_fov = fov;
            return true;
        }
    }
    {
        float f[7] = {};
        std::memcpy(f, raw, 28);
        bool fin = true;
        for (float v : f) if (!std::isfinite(v)) fin = false;
        const float lmag = std::fabs(f[0]) + std::fabs(f[1]) + std::fabs(f[2]);
        if (fin && lmag >= 50.0f && lmag <= 5e7f &&
            std::fabs(f[3]) <= 360.5f && std::fabs(f[4]) <= 360.5f && std::fabs(f[5]) <= 360.5f &&
            f[6] >= 20.0f && f[6] <= 140.0f) {
            out_is_double = false;
            out_loc = { f[0], f[1], f[2] };
            out_rot = { f[3], f[4], f[5] };
            out_fov = f[6];
            return true;
        }
    }
    return false;
}

static bool ReadSceneLoc(const byte_mem::Client& cli, uint64_t root, uint64_t loc_off, bool is_double, Vec3d& out) {
    if (!IsValidPtr(root) || loc_off == 0) return false;
    root = byte_mem::Client::UntagUserPtr(root);
    if (is_double) {
        double d[3] = {};
        if (!cli.ReadRaw(root + loc_off, d, sizeof(d))) return false;
        if (!std::isfinite(d[0]) || !std::isfinite(d[1]) || !std::isfinite(d[2])) return false;
        const double mag = std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]);
        if (mag < 1.0 || mag > 5e8) return false;
        out = { d[0], d[1], d[2] };
        return true;
    } else {
        float f[3] = {};
        if (!cli.ReadRaw(root + loc_off, f, sizeof(f))) return false;
        if (!std::isfinite(f[0]) || !std::isfinite(f[1]) || !std::isfinite(f[2])) return false;
        const float mag = std::fabs(f[0]) + std::fabs(f[1]) + std::fabs(f[2]);
        if (mag < 1.0f || mag > 5e7f) return false;
        out = { f[0], f[1], f[2] };
        return true;
    }
}

static void DumpLiveComponentStats(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                   uint64_t obj_ptr, const std::string& tag,
                                   const ReconState& st, DualLog& log, int depth = 0) {
    if (!IsValidPtr(obj_ptr) || depth > 2) return;
    obj_ptr = byte_mem::Client::UntagUserPtr(obj_ptr);
    const uint64_t cls = ObjClass(cli, obj_ptr, st.uobj_cls);
    if (!IsValidPtr(cls)) return;
    const std::string cnm = ObjName(cli, fn, cls, st.uobj_name);
    const auto props = CollectClassProps(cli, fn, cls, st, true, 10);
    log.Printf("  [%s] %s @ 0x%llx (%zu props)\n",
               tag.c_str(), cnm.c_str(), static_cast<unsigned long long>(obj_ptr), props.size());

    int printed = 0;
    for (const auto& p : props) {
        if (printed >= 50) break;
        if (p.type == "FloatProperty") {
            float v = 0.0f;
            if (cli.Read<float>(obj_ptr + p.offset, v) && std::isfinite(v)) {
                log.Printf("      +0x%04X %-36s (float)  = %.4f\n", p.offset, p.name.c_str(), v);
                printed++;
            }
        } else if (p.type == "DoubleProperty") {
            double v = 0.0;
            if (cli.Read<double>(obj_ptr + p.offset, v) && std::isfinite(v)) {
                log.Printf("      +0x%04X %-36s (double) = %.4f\n", p.offset, p.name.c_str(), v);
                printed++;
            }
        } else if (p.type == "IntProperty") {
            int32_t v = 0;
            if (cli.Read<int32_t>(obj_ptr + p.offset, v)) {
                log.Printf("      +0x%04X %-36s (int32)  = %d\n", p.offset, p.name.c_str(), v);
                printed++;
            }
        } else if (p.type == "StructProperty") {
            float vals[4] = {};
            if (cli.ReadRaw(obj_ptr + p.offset, vals, sizeof(vals))) {
                const bool gas_ok = std::isfinite(vals[2]) && std::isfinite(vals[3]) &&
                                    (std::fabs(vals[2]) > 0.0001f || std::fabs(vals[3]) > 0.0001f) &&
                                    std::fabs(vals[2]) < 1e7f && std::fabs(vals[3]) < 1e7f;
                if (gas_ok) {
                    log.Printf("      +0x%04X %-36s (GAS?)   Base=%.3f Cur=%.3f\n",
                               p.offset, p.name.c_str(), vals[2], vals[3]);
                    printed++;
                }
            }
        } else if (p.type == "ObjectProperty" && depth < 1) {
            const std::string plo = ToLowerStr(p.name);
            if (plo.find("attr") != std::string::npos || plo.find("stat") != std::string::npos ||
                plo.find("hp") != std::string::npos || plo.find("health") != std::string::npos ||
                plo.find("damage") != std::string::npos || plo.find("dmg") != std::string::npos ||
                plo.find("atk") != std::string::npos || plo.find("weapon") != std::string::npos ||
                plo.find("part") != std::string::npos || plo.find("combat") != std::string::npos) {
                uint64_t sub = 0;
                if (cli.Read<uint64_t>(obj_ptr + p.offset, sub) && IsValidPtr(sub)) {
                    DumpLiveComponentStats(cli, fn, sub, tag + "." + p.name, st, log, depth + 1);
                    printed++;
                }
            }
        } else if (p.type == "ArrayProperty") {
            const std::string plo = ToLowerStr(p.name);
            if (plo.find("attribute") != std::string::npos || plo.find("stat") != std::string::npos ||
                plo.find("part") != std::string::npos || plo.find("buff") != std::string::npos ||
                plo.find("weapon") != std::string::npos || plo.find("damage") != std::string::npos) {
                struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
                if (cli.Read(obj_ptr + p.offset, arr)) {
                    log.Printf("      +0x%04X %-36s (TArray) cnt=%d data=0x%llx\n",
                               p.offset, p.name.c_str(), arr.cnt,
                               static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(arr.data)));
                    printed++;
                    if (plo.find("attribute") != std::string::npos && IsValidPtr(arr.data) && arr.cnt > 0 && arr.cnt <= 32) {
                        const int n = std::min<int>(arr.cnt, 8);
                        uint64_t ptrs[8] = {};
                        if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(arr.data), ptrs, static_cast<uint32_t>(n * 8))) {
                            for (int k = 0; k < n; ++k) {
                                if (IsValidPtr(ptrs[k])) {
                                    DumpLiveComponentStats(cli, fn, ptrs[k], tag + "::Attr[" + std::to_string(k) + "]", st, log, depth + 1);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

static bool IsInterestingMhoClass(const std::string& nm) {
    const std::string lo = ToLowerStr(nm);
    if (lo.find("widget") != std::string::npos || lo.find("anim") != std::string::npos ||
        lo.find("sound") != std::string::npos || lo.find("audio") != std::string::npos ||
        lo.find("niagara") != std::string::npos || lo.find("particle") != std::string::npos ||
        lo.find("material") != std::string::npos || lo.find("ui_") != std::string::npos ||
        lo.find("widget") != std::string::npos) {
        return false;
    }
    static const char* kKeys[] = {
        "attributeset", "abilitysystem", "mhmonster", "mhcharacter", "mhavatar",
        "mhcombat", "mhdamage", "mhweapon", "mhpart", "mhstat", "mhhealth",
        "damage", "attack", "partbreak", "bodypart", "stamina"
    };
    for (const char* k : kKeys) {
        if (lo.find(k) != std::string::npos) return true;
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path = "";
    std::string pkg_name = "com.garena.game.mho";
    std::string out_report = "/data/local/tmp/mho_recon_report.txt";

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) dev_path = argv[++i];
        else if (std::strcmp(argv[i], "--pkg") == 0 && i + 1 < argc) pkg_name = argv[++i];
        else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_report = argv[++i];
    }

    DualLog log;
    log.Open(out_report);
    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — Monster Hunter Outlanders (UE5.5) RO Recon v1.1\n");
    log.Printf("  Timestamp: %s | Package: %s\n", CurrentTimestampUtc().c_str(), pkg_name.c_str());
    log.Printf("========================================================================\n");

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) {
        log.Printf("[ERROR] Cannot open kernel driver (%s / %s). Load byte_mem.ko first.\n",
                   dev_path.empty() ? "deviceless" : dev_path.c_str(), BYTE_DEV_PATH);
        return 1;
    }
    byte_info_req info{};
    if (!cli.GetInfo(info)) {
        log.Printf("[ERROR] BYTE_IOC_INFO failed.\n");
        return 1;
    }
    log.Printf("[OK] Driver API=0x%08X PageSize=%u\n", info.api_version, info.page_size);

    const int32_t pid = byte_mem::Client::FindPidByPackage(pkg_name.c_str());
    if (pid <= 0) {
        log.Printf("[ERROR] %s not running. Load into open world / camp first!\n", pkg_name.c_str());
        return 1;
    }
    cli.SetTargetPid(pid);
    log.Printf("[OK] PID=%d\n", pid);

    const auto maps = ReadProcMaps(pid);
    ModuleCluster ue5{};
    if (!ResolveRealModuleCluster(maps, "libUnreal.so", ue5, log)) {
        log.Printf("[ERROR] Could not resolve real libUnreal.so cluster.\n");
        return 1;
    }
    log.Printf("[OK] REAL libUnreal.so: 0x%016llx - 0x%016llx (%.2f MB)\n",
               static_cast<unsigned long long>(ue5.base),
               static_cast<unsigned long long>(ue5.file_end),
               static_cast<double>(ue5.file_end - ue5.base) / 1048576.0);
    AttachElfPtLoadBss(cli, maps, info.page_size, ue5, log);

    std::vector<MemoryRegionBuf> rw_regs;
    for (const auto& seg : ue5.writable_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
    }
    if (rw_regs.empty()) {
        log.Printf("[ERROR] Zero resident writable .data/.bss pages in libUnreal.so.\n");
        return 1;
    }

    ReconState st{};
    st.pkg = pkg_name;
    DynamicFNameResolver fnames;
    GObjMeta gobj{};
    LiveWorldCtx wctx{};

    for (int attempt = 0; attempt < 4; ++attempt) {
        if (attempt > 0) {
            usleep(150000);
            rw_regs.clear();
            for (const auto& seg : ue5.writable_segs) {
                MemoryRegionBuf rb;
                if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
            }
        }
        if (!fnames.Ready() && fnames.Discover(cli, rw_regs, ue5.base, ue5.bss_end, st)) {
            log.Printf("[OK] FNamePool     : CurBlock=0x%08llX Blocks=0x%08llX (hdr=%u shift=>>%u stride=%u xor=0x%02X)\n",
                       static_cast<unsigned long long>(st.rva_fname_cur),
                       static_cast<unsigned long long>(st.rva_fname_blocks),
                       st.fname_hdr, st.fname_shift, st.fname_stride, st.fname_xor);
        }
        if (gobj.objs_ptr == 0ULL && DiscoverGUObjectArray(cli, rw_regs, ue5.base, ue5.bss_end, gobj, st)) {
            log.Printf("[OK] GUObjectArray : RVA=0x%08llX (Num=%d Chunks=%d ChunkSz=%u Stride=%u)\n",
                       static_cast<unsigned long long>(st.rva_guobj),
                       gobj.num_el, gobj.num_ch, gobj.chunk_sz, gobj.stride);
        }
        if (fnames.Ready() && gobj.objs_ptr != 0ULL) {
            CalibrateUObjectHeader(cli, fnames, gobj, st, log);
        }
        if (fnames.Ready() && wctx.gworld == 0ULL) {
            DiscoverGWorld(cli, fnames, rw_regs, ue5.base, ue5.file_end, ue5.bss_end, st, wctx);
        }
        if (fnames.Ready() && gobj.objs_ptr != 0ULL && wctx.gworld != 0ULL) break;
    }

    if (!fnames.Ready() || gobj.objs_ptr == 0ULL) {
        log.Printf("[ERROR] Core anchors unresolved.\n");
        return 1;
    }

    // Collect Core UE5 classes + interesting MHO classes
    static const std::set<std::string> kCoreClasses = {
        "Actor", "Pawn", "Character", "SceneComponent", "Controller", "PlayerController",
        "PlayerCameraManager", "CameraCacheEntry", "MinimalViewInfo",
        "World", "Level", "GameInstance", "LocalPlayer", "GameStateBase",
        "PlayerState", "SkinnedMeshComponent", "AbilitySystemComponent", "AttributeSet"
    };
    std::unordered_map<std::string, uint64_t> core_cls;
    std::vector<std::pair<std::string, uint64_t>> mho_classes;
    std::set<std::string> seen_mho_cls;

    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));

    uint64_t cls_uclass = 0, cls_struct = 0, cls_bp = 0, cls_world = 0;
    struct RawMini { uint8_t b[0x38]; };
    std::vector<uint64_t> objs;
    std::vector<RawMini> hdrs(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;
    int best_fb_wsc = 0;

    for (int32_t ci = 0; ci < gobj.num_ch; ++ci) {
        const int32_t in_ch = std::min<int32_t>(
            static_cast<int32_t>(gobj.chunk_sz),
            gobj.num_el - ci * static_cast<int32_t>(gobj.chunk_sz));
        if (!ReadChunkStrideAligned(cli, chunks[static_cast<size_t>(ci)], in_ch, gobj.stride, info.page_size, objs)) continue;

        for (size_t bi = 0; bi < objs.size(); bi += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, objs.size() - bi);
            batch.clear();
            for (size_t k = 0; k < n; ++k) {
                hdrs[k] = {};
                byte_batch_item it{};
                it.target_addr = objs[bi + k];
                it.user_buf = reinterpret_cast<uint64_t>(&hdrs[k]);
                it.size = sizeof(RawMini);
                batch.push_back(it);
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch[k].status != 0) continue;
                uint64_t raw_cls = 0; uint32_t nidx = 0;
                std::memcpy(&raw_cls, hdrs[k].b + st.uobj_cls, 8);
                std::memcpy(&nidx, hdrs[k].b + st.uobj_name, 4);
                const uint64_t c = byte_mem::Client::UntagUserPtr(raw_cls);
                if (!IsValidPtr(c)) continue;

                if (wctx.gworld == 0ULL && ((cls_world != 0ULL && c == cls_world) ||
                    (cls_world == 0ULL && ObjName(cli, fnames, c, st.uobj_name) == "World"))) {
                    cls_world = c;
                    LiveWorldCtx cand{};
                    ReconState tmp = st;
                    const int sc = ScoreAndInspectWorld(cli, fnames, objs[bi + k], ue5.base, ue5.bss_end, tmp, cand);
                    if (sc > best_fb_wsc && cand.gworld != 0) {
                        best_fb_wsc = sc; st = tmp; wctx = cand;
                    }
                    continue;
                }

                bool is_meta = (c == cls_uclass || c == cls_struct || c == cls_bp);
                if (!is_meta) {
                    const std::string cnm = ObjName(cli, fnames, c, st.uobj_name);
                    if (cnm == "Class") { cls_uclass = c; is_meta = true; }
                    else if (cnm == "ScriptStruct") { cls_struct = c; is_meta = true; }
                    else if (cnm == "BlueprintGeneratedClass") { cls_bp = c; is_meta = true; }
                }
                if (!is_meta) continue;

                const std::string nm = fnames.Get(cli, nidx);
                if (nm.empty() || nm == "None") continue;
                if (kCoreClasses.count(nm) && core_cls.find(nm) == core_cls.end()) {
                    core_cls[nm] = objs[bi + k];
                }
                if (mho_classes.size() < 50U && IsInterestingMhoClass(nm) && seen_mho_cls.insert(nm).second) {
                    mho_classes.emplace_back(nm, objs[bi + k]);
                }
            }
        }
    }

    log.Printf("[OK] Found %zu / %zu core UE5 classes | %zu MHO combat/monster classes\n",
               core_cls.size(), kCoreClasses.size(), mho_classes.size());

    // Wide UE5.5 Reflection Calibration
    if (core_cls.count("Actor")) {
        CalibrateUe5Reflection(cli, fnames, core_cls["Actor"], ue5.base, ue5.bss_end, st, log);
    }

    // Apply reflected core offsets
    if (st.refl_ok) {
        auto getp = [&](const char* nm) {
            auto it = core_cls.find(nm);
            if (it == core_cls.end()) return std::vector<ReflectedProp>{};
            return CollectClassProps(cli, fnames, it->second, st, true, 10);
        };
        const auto pw = getp("World");
        const auto pgi = getp("GameInstance");
        const auto plp = getp("LocalPlayer");
        const auto ppc = getp("PlayerController");
        const auto pcam = getp("PlayerCameraManager");
        const auto pcce = getp("CameraCacheEntry");
        const auto pmvi = getp("MinimalViewInfo");
        const auto pact = getp("Actor");
        const auto psc = getp("SceneComponent");
        const auto pchr = getp("Character");
        const auto pgs = getp("GameStateBase");
        const auto pps = getp("PlayerState");
        const auto pskm = getp("SkinnedMeshComponent");

        FindPropOff(pw, "PersistentLevel", st.world_persistent_lvl);
        FindPropOff(pw, "Levels", st.world_levels);
        FindPropOff(pw, "GameState", st.world_game_state);
        FindPropOff(pw, "OwningGameInstance", st.world_owning_gi);
        FindPropOff(pgi, "LocalPlayers", st.gi_local_players);
        FindPropOff(plp, "PlayerController", st.lp_player_controller);
        FindPropOff(ppc, "AcknowledgedPawn", st.pc_ack_pawn);
        if (!st.pc_ack_pawn) FindPropOff(ppc, "Pawn", st.pc_ack_pawn);
        FindPropOff(ppc, "PlayerCameraManager", st.pc_cam_mgr);
        FindPropOff(ppc, "PlayerState", st.pc_player_state);
        FindPropOff(pact, "RootComponent", st.actor_root_comp);
        FindPropOff(psc, "RelativeLocation", st.scene_rel_loc);
        FindPropOff(psc, "RelativeRotation", st.scene_rel_rot);
        FindPropOff(pchr, "Mesh", st.char_mesh);
        FindPropOff(pgs, "PlayerArray", st.gs_player_array);
        FindPropOff(pps, "PawnPrivate", st.ps_pawn);
        FindPropOff(pps, "PlayerNamePrivate", st.ps_name);
        FindPropOff(pskm, "SkeletalMesh", st.skm_asset);
        if (!st.skm_asset) FindPropOff(pskm, "SkinnedAsset", st.skm_asset);

        uint64_t pov_in_cce = 0x10ULL;
        FindPropOff(pcce, "POV", pov_in_cce);
        uint64_t ccp = 0;
        if (FindPropOff(pcam, "CameraCachePrivate", ccp) || FindPropOff(pcam, "CameraCache", ccp)) {
            st.cam_pov_primary = ccp + pov_in_cce;
        }
        uint64_t vt = 0;
        if (FindPropOff(pcam, "ViewTarget", vt)) st.cam_pov_fallback = vt + 0x10ULL;
        FindPropOff(pmvi, "FOV", st.pov_fov_off);
        st.lwc_double = (st.pov_fov_off >= 0x30ULL);
    }

    // Reflection-INDEPENDENT live pointer scan on PlayerController (wctx.pc)
    if (IsValidPtr(wctx.pc)) {
        log.Printf("\n=== LIVE PLAYERCONTROLLER POINTER SCAN (0x%llx, Class='%s') ===\n",
                   static_cast<unsigned long long>(wctx.pc),
                   ObjName(cli, fnames, ObjClass(cli, wctx.pc, st.uobj_cls), st.uobj_name).c_str());

        if (st.pc_ack_pawn) {
            uint64_t lp = 0;
            if (cli.Read<uint64_t>(wctx.pc + st.pc_ack_pawn, lp) && IsValidPtr(lp)) wctx.local_pawn = byte_mem::Client::UntagUserPtr(lp);
        }
        if (st.pc_cam_mgr) {
            uint64_t cm = 0;
            if (cli.Read<uint64_t>(wctx.pc + st.pc_cam_mgr, cm) && IsValidPtr(cm)) wctx.cam_mgr = byte_mem::Client::UntagUserPtr(cm);
        }
        if (st.pc_player_state) {
            uint64_t ps = 0;
            if (cli.Read<uint64_t>(wctx.pc + st.pc_player_state, ps) && IsValidPtr(ps)) wctx.local_ps = byte_mem::Client::UntagUserPtr(ps);
        }

        std::vector<uint8_t> pcbuf(0x800, 0U);
        for (size_t o = 0; o < pcbuf.size(); o += 0x400) cli.ReadRaw(wctx.pc + o, pcbuf.data() + o, 0x400);
        for (uint32_t o = 0x100U; o + 8U <= pcbuf.size(); o += 8U) {
            uint64_t p = 0; std::memcpy(&p, pcbuf.data() + o, 8);
            if (!IsHeapPtr(p, ue5.base, ue5.bss_end)) continue;
            p = byte_mem::Client::UntagUserPtr(p);
            const uint64_t pc_c = ObjClass(cli, p, st.uobj_cls);
            if (!IsValidPtr(pc_c)) continue;
            const std::string cnm = ObjName(cli, fnames, pc_c, st.uobj_name);
            if (cnm.empty() || cnm == "None") continue;
            const std::string lo = ToLowerStr(cnm);
            if (lo.find("camera") != std::string::npos || lo.find("pawn") != std::string::npos ||
                lo.find("char") != std::string::npos || lo.find("avatar") != std::string::npos ||
                lo.find("hunter") != std::string::npos || lo.find("playerstate") != std::string::npos ||
                lo.find("ability") != std::string::npos || lo.find("combat") != std::string::npos) {
                log.Printf("  PC+0x%03X -> %-40s @ 0x%llx\n", o, cnm.c_str(), static_cast<unsigned long long>(p));
            }
            if (wctx.cam_mgr == 0 && lo.find("cameramanager") != std::string::npos) {
                wctx.cam_mgr = p; st.pc_cam_mgr = o;
            }
            if (wctx.local_ps == 0 && lo.find("playerstate") != std::string::npos) {
                wctx.local_ps = p; st.pc_player_state = o;
            }
            if (wctx.local_pawn == 0 &&
                (lo.find("character") != std::string::npos || lo.find("avatar") != std::string::npos ||
                 lo.find("hunter") != std::string::npos || lo.find("pawn") != std::string::npos) &&
                lo.find("controller") == std::string::npos && lo.find("pet") == std::string::npos &&
                lo.find("component") == std::string::npos) {
                wctx.local_pawn = p; st.pc_ack_pawn = o;
            }
        }
    }

    // Live Camera POV probe (reflected first, then full value-signature sweep +0x200..+0x3400)
    if (IsValidPtr(wctx.cam_mgr)) {
        bool is_dbl = st.lwc_double;
        if ((st.cam_pov_primary && ProbePovAt(cli, wctx.cam_mgr, st.cam_pov_primary, is_dbl, wctx.cam_loc, wctx.cam_rot, wctx.cam_fov)) ||
            (st.cam_pov_fallback && ProbePovAt(cli, wctx.cam_mgr, st.cam_pov_fallback, is_dbl, wctx.cam_loc, wctx.cam_rot, wctx.cam_fov))) {
            wctx.cam_valid = true;
            st.lwc_double = is_dbl;
        } else {
            for (uint32_t o = 0x200U; o <= 0x3400U; o += 0x10U) {
                if (ProbePovAt(cli, wctx.cam_mgr, o, is_dbl, wctx.cam_loc, wctx.cam_rot, wctx.cam_fov)) {
                    st.cam_pov_primary = o;
                    st.lwc_double = is_dbl;
                    st.pov_fov_off = is_dbl ? 0x30ULL : 0x18ULL;
                    wctx.cam_valid = true;
                    break;
                }
            }
        }
    }

    // Reflection-INDEPENDENT LocalPawn RootComponent + RelativeLocation calibration
    if (IsValidPtr(wctx.local_pawn)) {
        if (st.actor_root_comp) {
            uint64_t rt = 0;
            if (cli.Read<uint64_t>(wctx.local_pawn + st.actor_root_comp, rt) && IsValidPtr(rt)) {
                wctx.local_root = byte_mem::Client::UntagUserPtr(rt);
            }
        }
        if (!wctx.local_root) {
            uint8_t pbuf[0x400] = {};
            cli.ReadRaw(wctx.local_pawn, pbuf, sizeof(pbuf));
            for (uint32_t o = 0x100U; o + 8U <= sizeof(pbuf); o += 8U) {
                uint64_t p = 0; std::memcpy(&p, pbuf + o, 8);
                if (!IsHeapPtr(p, ue5.base, ue5.bss_end)) continue;
                p = byte_mem::Client::UntagUserPtr(p);
                const std::string cnm = ObjName(cli, fnames, ObjClass(cli, p, st.uobj_cls), st.uobj_name);
                if (cnm == "CapsuleComponent" || cnm == "SceneComponent" || cnm.find("Capsule") != std::string::npos) {
                    wctx.local_root = p; st.actor_root_comp = o; break;
                }
            }
        }
        if (IsValidPtr(wctx.local_root)) {
            if (st.scene_rel_loc && ReadSceneLoc(cli, wctx.local_root, st.scene_rel_loc, st.lwc_double, wctx.local_pos)) {
                wctx.has_local_pos = true;
            } else if (wctx.cam_valid) {
                uint8_t rbuf[0x300] = {};
                cli.ReadRaw(wctx.local_root, rbuf, sizeof(rbuf));
                double best_err = 1e9;
                uint64_t best_off = 0;
                Vec3d best_p{};
                for (uint32_t o = 0xE0U; o + 24U <= sizeof(rbuf); o += 4U) {
                    Vec3d cand{};
                    if (st.lwc_double) {
                        double d[3] = {}; std::memcpy(d, rbuf + o, 24);
                        if (!std::isfinite(d[0]) || !std::isfinite(d[1]) || !std::isfinite(d[2])) continue;
                        cand = { d[0], d[1], d[2] };
                    } else {
                        float f[3] = {}; std::memcpy(f, rbuf + o, 12);
                        if (!std::isfinite(f[0]) || !std::isfinite(f[1]) || !std::isfinite(f[2])) continue;
                        cand = { f[0], f[1], f[2] };
                    }
                    const double err = std::hypot(cand.x - wctx.cam_loc.x, cand.y - wctx.cam_loc.y) +
                                       std::fabs(cand.z - wctx.cam_loc.z);
                    if (err < 1200.0 && err < best_err) {
                        best_err = err; best_off = o; best_p = cand;
                    }
                }
                if (best_off != 0) {
                    st.scene_rel_loc = best_off;
                    wctx.local_pos = best_p;
                    wctx.has_local_pos = true;
                }
            }
        }
    }

    log.Printf("\n=== CORE UE5.5 OFFSETS SUMMARY ===\n");
    log.Printf("GWorld       : 0x%llx (RVA=0x%08llX, bss=%d, Map='%s')\n",
               static_cast<unsigned long long>(wctx.gworld),
               static_cast<unsigned long long>(st.rva_gworld),
               st.gworld_from_bss ? 1 : 0, st.map_name.c_str());
    log.Printf("World/Level  : PLevel=+0x%llX Levels=+0x%llX GS=+0x%llX GI=+0x%llX Actors=+0x%llX\n",
               static_cast<unsigned long long>(st.world_persistent_lvl),
               static_cast<unsigned long long>(st.world_levels),
               static_cast<unsigned long long>(st.world_game_state),
               static_cast<unsigned long long>(st.world_owning_gi),
               static_cast<unsigned long long>(st.level_actors));
    log.Printf("PC/Cam/Pawn  : LP=+0x%llX PC=+0x%llX AckPawn=+0x%llX CamMgr=+0x%llX PS=+0x%llX POV=+0x%llX/+0x%llX FOV=+0x%llX (%s)\n",
               static_cast<unsigned long long>(st.gi_local_players),
               static_cast<unsigned long long>(st.lp_player_controller),
               static_cast<unsigned long long>(st.pc_ack_pawn),
               static_cast<unsigned long long>(st.pc_cam_mgr),
               static_cast<unsigned long long>(st.pc_player_state),
               static_cast<unsigned long long>(st.cam_pov_primary),
               static_cast<unsigned long long>(st.cam_pov_fallback),
               static_cast<unsigned long long>(st.pov_fov_off),
               st.lwc_double ? "UE5-DOUBLE-LWC" : "FLOAT32");
    log.Printf("Actor/Char   : Root=+0x%llX RelLoc=+0x%llX RelRot=+0x%llX Mesh=+0x%llX SkmAsset=+0x%llX\n",
               static_cast<unsigned long long>(st.actor_root_comp),
               static_cast<unsigned long long>(st.scene_rel_loc),
               static_cast<unsigned long long>(st.scene_rel_rot),
               static_cast<unsigned long long>(st.char_mesh),
               static_cast<unsigned long long>(st.skm_asset));
    log.Printf("Live Cam     : valid=%d Loc=(%.1f, %.1f, %.1f) Rot=(%.1f, %.1f, %.1f) FOV=%.1f\n",
               wctx.cam_valid ? 1 : 0, wctx.cam_loc.x, wctx.cam_loc.y, wctx.cam_loc.z,
               wctx.cam_rot.x, wctx.cam_rot.y, wctx.cam_rot.z, wctx.cam_fov);
    log.Printf("Live Local   : Pawn=0x%llx Root=0x%llx PosValid=%d Pos=(%.1f, %.1f, %.1f)\n",
               static_cast<unsigned long long>(wctx.local_pawn),
               static_cast<unsigned long long>(wctx.local_root),
               wctx.has_local_pos ? 1 : 0, wctx.local_pos.x, wctx.local_pos.y, wctx.local_pos.z);

    // ========================================================================
    // 1. Live PersistentLevel Actor Census + MHMonsterController -> Monster Pawn
    // ========================================================================
    uint64_t sample_monster = 0ULL;
    uint64_t sample_small_monster = 0ULL;
    std::vector<uint64_t> monster_controllers;

    if (IsValidPtr(wctx.level) && st.level_actors != 0) {
        struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
        if (cli.Read(wctx.level + st.level_actors, arr) && IsValidPtr(arr.data) && arr.cnt > 0 && arr.cnt <= 32768) {
            const int32_t rn = std::min<int32_t>(arr.cnt, 4096);
            std::vector<uint64_t> aptrs(static_cast<size_t>(rn), 0ULL);
            if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(arr.data), aptrs.data(),
                            static_cast<uint32_t>(aptrs.size() * 8U))) {
                struct ClsStat { int cnt = 0; double min_dist_m = 1e9; uint64_t sample = 0; };
                std::map<std::string, ClsStat> census;
                for (uint64_t ap : aptrs) {
                    ap = byte_mem::Client::UntagUserPtr(ap);
                    if (!IsValidPtr(ap) || ap == wctx.local_pawn) continue;
                    const uint64_t ac = ObjClass(cli, ap, st.uobj_cls);
                    if (!IsValidPtr(ac)) continue;
                    const std::string cnm = ObjName(cli, fnames, ac, st.uobj_name);
                    if (cnm.empty() || cnm == "None") continue;

                    if (cnm.find("MHMonsterController") != std::string::npos && monster_controllers.size() < 8U) {
                        monster_controllers.push_back(ap);
                    }
                    if (!sample_small_monster &&
                        (cnm.find("Xiaozeilong") != std::string::npos || cnm.find("Helmcrab") != std::string::npos ||
                         ToLowerStr(cnm).find("monster") != std::string::npos)) {
                        if (cnm.find("Controller") == std::string::npos && cnm.find("Proxy") == std::string::npos) {
                            sample_small_monster = ap;
                        }
                    }

                    auto& cs = census[cnm];
                    cs.cnt++;
                    uint64_t rt = 0;
                    Vec3d pos{};
                    if (st.actor_root_comp && cli.Read<uint64_t>(ap + st.actor_root_comp, rt) &&
                        ReadSceneLoc(cli, rt, st.scene_rel_loc, st.lwc_double, pos)) {
                        double dm = 0.0;
                        if (wctx.has_local_pos) {
                            const double dx = pos.x - wctx.local_pos.x;
                            const double dy = pos.y - wctx.local_pos.y;
                            const double dz = pos.z - wctx.local_pos.z;
                            dm = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.01;
                        }
                        if (cs.sample == 0 || dm < cs.min_dist_m) {
                            cs.min_dist_m = dm;
                            cs.sample = ap;
                        }
                    } else if (cs.sample == 0) {
                        cs.sample = ap;
                    }
                }

                // Follow MHMonsterController_C -> Pawn (via reflected Controller::Pawn or pointer scan)
                uint64_t ctrl_pawn_off = 0;
                if (st.refl_ok && core_cls.count("Controller")) {
                    const auto pc_p = CollectClassProps(cli, fnames, core_cls["Controller"], st, true, 6);
                    FindPropOff(pc_p, "Pawn", ctrl_pawn_off);
                }
                for (uint64_t mc : monster_controllers) {
                    if (ctrl_pawn_off) {
                        uint64_t mp = 0;
                        if (cli.Read<uint64_t>(mc + ctrl_pawn_off, mp) && IsValidPtr(mp)) {
                            sample_monster = byte_mem::Client::UntagUserPtr(mp);
                            break;
                        }
                    }
                }
                if (!sample_monster) sample_monster = sample_small_monster;

                std::vector<std::pair<std::string, ClsStat>> sorted(census.begin(), census.end());
                std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
                    const bool a_has = a.second.min_dist_m < 1e8;
                    const bool b_has = b.second.min_dist_m < 1e8;
                    if (a_has != b_has) return a_has;
                    if (a_has && b_has) return a.second.min_dist_m < b.second.min_dist_m;
                    return a.second.cnt > b.second.cnt;
                });
                log.Printf("\n=== LIVE PERSISTENTLEVEL ACTOR CENSUS (total=%d, unique=%zu, closest first) ===\n",
                           arr.cnt, sorted.size());
                for (size_t i = 0; i < std::min<size_t>(sorted.size(), 55U); ++i) {
                    const auto& kv = sorted[i];
                    if (kv.second.min_dist_m < 1e8) {
                        log.Printf("  %4dx  %-44s  minDist=%6.1fm  sample=0x%llx\n",
                                   kv.second.cnt, kv.first.c_str(), kv.second.min_dist_m,
                                   static_cast<unsigned long long>(kv.second.sample));
                    } else {
                        log.Printf("  %4dx  %-44s  minDist=   N/A  sample=0x%llx\n",
                                   kv.second.cnt, kv.first.c_str(),
                                   static_cast<unsigned long long>(kv.second.sample));
                    }
                }
            }
        }
    }

    // ========================================================================
    // 2. LocalPawn, LocalPlayerState & Live Monster Component + GAS/Stat Dump
    // ========================================================================
    auto inspect_actor_tree = [&](uint64_t actor, const char* title) {
        if (!IsValidPtr(actor) || !st.refl_ok) return;
        const uint64_t acls = ObjClass(cli, actor, st.uobj_cls);
        if (!IsValidPtr(acls)) return;

        log.Printf("\n=== %s CLASS HIERARCHY & LIVE COMPONENTS (0x%llx) ===\n",
                   title, static_cast<unsigned long long>(actor));
        uint64_t cur = acls;
        std::string chain;
        for (int h = 0; h < 12 && IsValidPtr(cur); ++h) {
            const std::string nm = ObjName(cli, fnames, cur, st.uobj_name);
            if (nm.empty()) break;
            if (!chain.empty()) chain += " -> ";
            chain += nm;
            if (nm == "Object") break;
            uint64_t sup = 0;
            if (!cli.Read<uint64_t>(cur + st.ref_super, sup)) break;
            cur = byte_mem::Client::UntagUserPtr(sup);
        }
        log.Printf("  SuperChain: %s\n", chain.c_str());

        const auto props = CollectClassProps(cli, fnames, acls, st, true, 12);
        log.Printf("  Reflected Properties (%zu total) — Live Object/Combat/Stat Fields:\n", props.size());
        for (const auto& p : props) {
            const std::string lo = ToLowerStr(p.name);
            const bool interesting =
                p.type == "ObjectProperty" ||
                lo.find("hp") != std::string::npos || lo.find("health") != std::string::npos ||
                lo.find("atk") != std::string::npos || lo.find("attack") != std::string::npos ||
                lo.find("dmg") != std::string::npos || lo.find("damage") != std::string::npos ||
                lo.find("def") != std::string::npos || lo.find("stamina") != std::string::npos ||
                lo.find("weapon") != std::string::npos || lo.find("part") != std::string::npos ||
                lo.find("ability") != std::string::npos || lo.find("attr") != std::string::npos ||
                lo.find("combat") != std::string::npos || lo.find("skill") != std::string::npos ||
                lo.find("buff") != std::string::npos || lo.find("monster") != std::string::npos ||
                lo.find("mult") != std::string::npos || lo.find("rate") != std::string::npos;
            if (!interesting) continue;

            if (p.type == "ObjectProperty") {
                uint64_t sub = 0;
                if (cli.Read<uint64_t>(actor + p.offset, sub) && IsValidPtr(sub)) {
                    sub = byte_mem::Client::UntagUserPtr(sub);
                    const std::string scnm = ObjName(cli, fnames, ObjClass(cli, sub, st.uobj_cls), st.uobj_name);
                    log.Printf("    +0x%04X %-34s -> %s @ 0x%llx [%s]\n",
                               p.offset, p.name.c_str(), scnm.c_str(),
                               static_cast<unsigned long long>(sub), p.owner_cls.c_str());
                    const std::string sclo = ToLowerStr(scnm);
                    if (sclo.find("ability") != std::string::npos || sclo.find("attr") != std::string::npos ||
                        sclo.find("combat") != std::string::npos || sclo.find("damage") != std::string::npos ||
                        sclo.find("stat") != std::string::npos || sclo.find("health") != std::string::npos ||
                        sclo.find("weapon") != std::string::npos || sclo.find("part") != std::string::npos ||
                        sclo.find("buff") != std::string::npos || sclo.find("skill") != std::string::npos ||
                        sclo.find("data") != std::string::npos || sclo.find("equip") != std::string::npos) {
                        DumpLiveComponentStats(cli, fnames, sub, std::string(title) + "." + p.name, st, log, 0);
                    }
                }
            } else {
                log.Printf("    +0x%04X %-34s (%s) [%s]\n",
                           p.offset, p.name.c_str(), p.type.c_str(), p.owner_cls.c_str());
            }
        }
    };

    inspect_actor_tree(wctx.local_pawn, "LOCAL_PAWN");
    if (IsValidPtr(wctx.local_ps)) inspect_actor_tree(wctx.local_ps, "LOCAL_PLAYER_STATE");
    if (IsValidPtr(sample_monster)) inspect_actor_tree(sample_monster, "LIVE_MONSTER");

    // ========================================================================
    // 3. Global MHO Combat / Attribute / Monster Class Reflection Dump
    // ========================================================================
    if (st.refl_ok && !mho_classes.empty()) {
        log.Printf("\n=== MHO INTERESTING CLASSES REFLECTION DUMP (%zu matched) ===\n", mho_classes.size());
        for (size_t i = 0; i < std::min<size_t>(mho_classes.size(), 30U); ++i) {
            const auto& kv = mho_classes[i];
            const auto props = CollectClassProps(cli, fnames, kv.second, st, false, 1);
            log.Printf("  Class %s (%zu own props):\n", kv.first.c_str(), props.size());
            for (size_t j = 0; j < std::min<size_t>(props.size(), 20U); ++j) {
                log.Printf("    +0x%04X %-36s (%s)\n",
                           props[j].offset, props[j].name.c_str(), props[j].type.c_str());
            }
        }
    }

    log.Printf("\n========================================================================\n");
    log.Printf("  Recon v1.1 Complete -> %s\n", out_report.c_str());
    log.Printf("========================================================================\n");
    return 0;
}
