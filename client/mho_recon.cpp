// BYTE Engineering — Monster Hunter Outlanders (UE5.5 ARM64) Combat/Attribute & ESP Deep Recon v1.2
// Target  : com.garena.game.mho (libUnreal.so + libanogs.so)
// Strictly 100% READ-ONLY (Zero writes, zero .text patches).
// v1.2 Targets (verified from Forest_WP v1.1 live dump):
//   1) Scans UEnum objects in GUObjectArray matching Attribute/Stat/Damage/Part to map exact enum index -> name
//   2) Dumps ALL non-zero floats in ReplicatedAttributeCollection (+0x0898) & AttributeCollection (+0x1ED8)
//      on BOTH LocalPawn (BP_MHCharacter_C) and Live Monster (MHMonster_C), paired with Enum names if found
//   3) Dumps ArashiPlayerAttackComponent (+0x1038), MHTsModifierComponent (+0x1128), MHActorShieldComponent (+0x10D0),
//      MHCombatResourceManagementComponent (+0x0FF8), MHTsWeaponAuxiliaryComponent (+0x10C8),
//      and MonsterBreakablePartComponent (+0x1250) + ArashiMonsterAttackComponent (+0x12D0) + AttackConfig (+0x1308)
//   4) Reads live MonsterIDNative (+0xC68) & IsBossMonsterNative (+0xCA0) across all spawned MHMonsterBase actors
//   5) Probes DKMasterComponent (+0x418) for UE5 FTransform BoneArray offsets for optional 3D skeleton ESP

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
    int32_t array_dim = 1;
    int32_t elem_size = 0;
    uint8_t byte_mask = 0xFFU;
};

struct ReconState {
    std::string pkg = "com.garena.game.mho";
    std::string map_name = "unknown";

    uint64_t rva_fname_cur = 0;
    uint64_t rva_fname_blocks = 0;
    uint64_t rva_guobj = 0;

    uint64_t uobj_cls = 0x10;
    uint64_t uobj_outer = 0x18;
    uint64_t uobj_name = 0x20;

    uint32_t ref_super = 0x40;
    uint32_t ref_child_props = 0x50;
    uint32_t ref_ff_class = 0x08;
    uint32_t ref_ff_cls_name = 0x00;
    uint32_t ref_ff_next = 0x18;
    uint32_t ref_ff_name = 0x20;
    uint32_t ref_fp_offset = 0x60;
    uint32_t ref_fp_bool_mask = 0x6E;

    uint64_t world_persistent_lvl = 0x30;
    uint64_t world_owning_gi = 0x1F8;
    uint64_t level_actors = 0xA0;
    uint64_t gi_local_players = 0x38;
    uint64_t lp_player_controller = 0x30;
    uint64_t pc_ack_pawn = 0x440;
    uint64_t actor_root_comp = 0x1D0;
    uint64_t scene_rel_loc = 0x150;
    uint64_t char_mesh = 0x418;
};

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
                                     ModuleCluster& out_real) {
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

static void AttachElfPtLoadBss(const byte_mem::Client& cli,
                               const std::vector<MapSegment>& all_maps,
                               uint32_t page_size,
                               ModuleCluster& mc) {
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
                    attached_any = true;
                }
            }
        }
    }
    if (!attached_any) {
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

class DynamicFNameResolver {
public:
    bool Ready() const { return ready_; }

    bool Discover(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                  uint64_t mod_base, uint64_t mod_end, ReconState& st) {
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
                if (sample[2] == 'N' && sample[3] == 'o' && sample[4] == 'n' && sample[5] == 'e' &&
                    ContainsBytes(sample, 256, "ByteProperty")) {
                    blocks_va_ = reg.start + off + blk_delta;
                    cur_block_ = cur_blk;
                    ready_ = true;
                    st.rva_fname_cur = (reg.start + off) - mod_base;
                    st.rva_fname_blocks = blocks_va_ - mod_base;
                    return true;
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
        const uint32_t off = (idx & 0xFFFFU) * 2U;
        if (blk > cur_block_ + 32U || blk >= 8192U) return "";

        uint64_t bptr = 0;
        auto bit = blocks_.find(blk);
        if (bit != blocks_.end()) {
            bptr = bit->second;
        } else {
            uint64_t raw_b = 0;
            if (!cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, raw_b) || !IsValidPtr(raw_b)) return "";
            bptr = byte_mem::Client::UntagUserPtr(raw_b);
            blocks_[blk] = bptr;
        }
        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0; std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> 6U);
        if (len == 0 || len > 128U) return "";

        std::string out;
        out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[2U + i]);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 128U; ++i) {
                uint16_t wc = 0; std::memcpy(&wc, buf + 2U + i * 2, 2);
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
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> cache_;
};

struct GObjMeta {
    uint64_t objs_va = 0;
    uint64_t objs_ptr = 0;
    int32_t num_el = 0;
    int32_t num_ch = 0;
    uint32_t chunk_sz = 65536;
    uint32_t stride = 24;
};

static std::string ObjName(const byte_mem::Client& cli, DynamicFNameResolver& fn, uint64_t obj, uint64_t name_off) {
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

static std::string ReadUeFString(const byte_mem::Client& cli, uint64_t addr, size_t max_chars = 48) {
    struct { uint64_t data; int32_t cnt; int32_t mx; } fs{};
    if (!cli.Read(addr, fs) || !IsValidPtr(fs.data) || fs.cnt <= 1 || fs.cnt > 256) return "";
    const size_t n = std::min<size_t>(static_cast<size_t>(fs.cnt - 1), max_chars);
    std::vector<uint16_t> u16(n, 0);
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(fs.data), u16.data(), static_cast<uint32_t>(n * 2))) return "";
    std::string out;
    out.reserve(n);
    for (uint16_t ch : u16) {
        if (ch == 0) break;
        if (ch >= 32 && ch < 127) out.push_back(static_cast<char>(ch));
    }
    return out;
}

static bool DiscoverGUObjectArray(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                                  uint64_t mod_base, uint64_t mod_end, GObjMeta& meta, ReconState& st) {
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
            uint64_t ch0 = 0;
            if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(objs), ch0) || !IsHeapPtr(ch0, mod_base, mod_end)) continue;
            meta.objs_va = reg.start + off;
            meta.objs_ptr = byte_mem::Client::UntagUserPtr(objs);
            meta.num_el = ne;
            meta.num_ch = nc;
            meta.chunk_sz = 65536U;
            meta.stride = 24U;
            st.rva_guobj = meta.objs_va - mod_base;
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

static std::vector<ReflectedProp> CollectClassProps(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                                    uint64_t cls_ptr, const ReconState& st,
                                                    bool walk_super = true, int max_depth = 12) {
    std::vector<ReflectedProp> out;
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
                int32_t adim = 1, esz = 0;
                std::memcpy(&fcls, buf + st.ref_ff_class, 8);
                std::memcpy(&nxt,  buf + st.ref_ff_next, 8);
                std::memcpy(&fi,   buf + st.ref_ff_name, 4);
                std::memcpy(&adim, buf + st.ref_fp_offset - 0x18U, 4);
                std::memcpy(&esz,  buf + st.ref_fp_offset - 0x14U, 4);
                std::memcpy(&poff, buf + st.ref_fp_offset, 4);
                const std::string pnm = fn.Get(cli, fi);
                if (!pnm.empty() && pnm != "None" && poff < 0x20000U && seen_names.insert(pnm).second) {
                    ReflectedProp rp{};
                    rp.name = pnm;
                    rp.owner_cls = owner_nm;
                    rp.offset = poff;
                    rp.array_dim = (adim >= 1 && adim <= 4096) ? adim : 1;
                    rp.elem_size = (esz >= 1 && esz <= 4096) ? esz : 0;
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

static bool InheritsFrom(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                         uint64_t cls_ptr, const ReconState& st, const char* target_super) {
    uint64_t cur = byte_mem::Client::UntagUserPtr(cls_ptr);
    for (int h = 0; h < 14 && IsValidPtr(cur); ++h) {
        const std::string nm = ObjName(cli, fn, cur, st.uobj_name);
        if (nm == target_super) return true;
        if (nm == "Object" || nm.empty()) break;
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur + st.ref_super, sup)) break;
        cur = byte_mem::Client::UntagUserPtr(sup);
    }
    return false;
}

static bool ReadUeEnumEntries(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                              uint64_t enum_obj, std::vector<std::pair<int64_t, std::string>>& out_entries) {
    out_entries.clear();
    uint8_t eb[0x80] = {};
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(enum_obj), eb, sizeof(eb))) return false;
    for (uint32_t o = 0x30U; o + 16U <= sizeof(eb); o += 8U) {
        uint64_t d = 0; int32_t cnt = 0, mx = 0;
        std::memcpy(&d, eb + o, 8);
        std::memcpy(&cnt, eb + o + 8, 4);
        std::memcpy(&mx, eb + o + 12, 4);
        if (!IsValidPtr(d) || cnt < 3 || cnt > 4096 || mx < cnt || mx > 8192) continue;
        const int32_t rn = std::min<int32_t>(cnt, 1024);
        std::vector<uint8_t> raw(static_cast<size_t>(rn) * 16U, 0U);
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(d), raw.data(), static_cast<uint32_t>(raw.size()))) continue;
        int ok = 0;
        std::vector<std::pair<int64_t, std::string>> tmp;
        tmp.reserve(static_cast<size_t>(rn));
        for (int32_t i = 0; i < rn; ++i) {
            uint32_t fi = 0; int64_t val = 0;
            std::memcpy(&fi, raw.data() + static_cast<size_t>(i) * 16U, 4);
            std::memcpy(&val, raw.data() + static_cast<size_t>(i) * 16U + 8U, 8);
            const std::string nm = fn.Get(cli, fi);
            if (!nm.empty() && nm != "None" && nm.find("::") != std::string::npos) {
                ok++;
                tmp.emplace_back(val, nm);
            }
        }
        if (ok >= std::max(3, rn / 2)) {
            out_entries = std::move(tmp);
            return true;
        }
    }
    return false;
}

static void DumpAllPropsAndLiveVals(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                    uint64_t obj, const char* title, const ReconState& st, DualLog& log) {
    if (!IsValidPtr(obj)) return;
    obj = byte_mem::Client::UntagUserPtr(obj);
    const uint64_t cls = ObjClass(cli, obj, st.uobj_cls);
    if (!IsValidPtr(cls)) return;
    const std::string cnm = ObjName(cli, fn, cls, st.uobj_name);
    const auto props = CollectClassProps(cli, fn, cls, st, true, 10);
    log.Printf("\n--- [%s] %s @ 0x%llx (%zu props) ---\n",
               title, cnm.c_str(), static_cast<unsigned long long>(obj), props.size());
    for (const auto& p : props) {
        if (p.owner_cls == "ActorComponent" || p.owner_cls == "SceneComponent" ||
            p.owner_cls == "PrimitiveComponent") continue;
        if (p.type == "FloatProperty") {
            float v = 0.0f;
            cli.Read<float>(obj + p.offset, v);
            log.Printf("  +0x%04X %-40s (float[%d])  = %.4f  [%s]\n",
                       p.offset, p.name.c_str(), p.array_dim, std::isfinite(v) ? v : -9999.0f, p.owner_cls.c_str());
        } else if (p.type == "DoubleProperty") {
            double v = 0.0;
            cli.Read<double>(obj + p.offset, v);
            log.Printf("  +0x%04X %-40s (double[%d]) = %.4f  [%s]\n",
                       p.offset, p.name.c_str(), p.array_dim, std::isfinite(v) ? v : -9999.0, p.owner_cls.c_str());
        } else if (p.type == "IntProperty") {
            int32_t v = 0;
            cli.Read<int32_t>(obj + p.offset, v);
            log.Printf("  +0x%04X %-40s (int32)     = %d  [%s]\n",
                       p.offset, p.name.c_str(), v, p.owner_cls.c_str());
        } else if (p.type == "BoolProperty") {
            uint8_t b = 0;
            cli.Read<uint8_t>(obj + p.offset, b);
            log.Printf("  +0x%04X %-40s (bool m=0x%02X)= %d  [%s]\n",
                       p.offset, p.name.c_str(), p.byte_mask, (b & p.byte_mask) ? 1 : 0, p.owner_cls.c_str());
        } else if (p.type == "ObjectProperty") {
            uint64_t sub = 0;
            cli.Read<uint64_t>(obj + p.offset, sub);
            sub = byte_mem::Client::UntagUserPtr(sub);
            std::string sc = IsValidPtr(sub) ? ObjName(cli, fn, ObjClass(cli, sub, st.uobj_cls), st.uobj_name) : "NULL";
            log.Printf("  +0x%04X %-40s (ObjPtr)    = 0x%llx (%s)  [%s]\n",
                       p.offset, p.name.c_str(), static_cast<unsigned long long>(sub), sc.c_str(), p.owner_cls.c_str());
        } else if (p.type == "ArrayProperty") {
            struct { uint64_t d; int32_t c; int32_t m; } ta{};
            cli.Read(obj + p.offset, ta);
            log.Printf("  +0x%04X %-40s (TArray)    = cnt=%d max=%d data=0x%llx  [%s]\n",
                       p.offset, p.name.c_str(), ta.c, ta.m,
                       static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(ta.d)), p.owner_cls.c_str());
        } else if (p.type == "MapProperty") {
            struct { uint64_t d; int32_t c; int32_t m; } tm{};
            cli.Read(obj + p.offset, tm);
            log.Printf("  +0x%04X %-40s (TMap)      = num=%d max=%d data=0x%llx  [%s]\n",
                       p.offset, p.name.c_str(), tm.c, tm.m,
                       static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(tm.d)), p.owner_cls.c_str());
        } else if (p.type == "StrProperty") {
            std::string s = ReadUeFString(cli, obj + p.offset, 40);
            log.Printf("  +0x%04X %-40s (FString)   = '%s'  [%s]\n",
                       p.offset, p.name.c_str(), s.c_str(), p.owner_cls.c_str());
        } else {
            log.Printf("  +0x%04X %-40s (%s dim=%d esz=%d)  [%s]\n",
                       p.offset, p.name.c_str(), p.type.c_str(), p.array_dim, p.elem_size, p.owner_cls.c_str());
        }
    }
}

static void DumpAttributeFloatArray(const byte_mem::Client& cli, uint64_t comp_ptr,
                                    uint32_t arr_off, uint32_t num_floats, const char* tag,
                                    const std::unordered_map<int64_t, std::string>& attr_enum,
                                    DualLog& log) {
    if (!IsValidPtr(comp_ptr) || num_floats == 0 || num_floats > 4096) return;
    std::vector<float> vals(num_floats, 0.0f);
    const uint32_t total_b = num_floats * 4U;
    uint8_t* dst = reinterpret_cast<uint8_t*>(vals.data());
    uint32_t got = 0;
    while (got < total_b) {
        const uint32_t ch = std::min<uint32_t>(2048U, total_b - got);
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(comp_ptr) + arr_off + got, dst + got, ch)) break;
        got += ch;
    }
    const uint32_t n = got / 4U;
    int nz = 0;
    for (uint32_t i = 0; i < n; ++i) {
        if (std::isfinite(vals[i]) && std::fabs(vals[i]) > 1e-5f && std::fabs(vals[i]) < 1e9f) nz++;
    }
    log.Printf("\n  [%s @ +0x%04X] read=%u floats, non-zero=%d:\n", tag, arr_off, n, nz);
    int printed = 0;
    for (uint32_t i = 0; i < n && printed < 160; ++i) {
        const float v = vals[i];
        if (!std::isfinite(v) || std::fabs(v) <= 1e-5f || std::fabs(v) >= 1e9f) continue;
        auto it = attr_enum.find(static_cast<int64_t>(i));
        const char* enm = (it != attr_enum.end()) ? it->second.c_str() : "";
        log.Printf("    idx[%4u] (+0x%04X) = %12.4f  %s\n", i, arr_off + i * 4U, v, enm);
        printed++;
    }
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
    log.Printf("  BYTE Engineering — MH Outlanders (UE5.5) Attribute & Combat Recon v1.2\n");
    log.Printf("  Timestamp: %s | Package: %s\n", CurrentTimestampUtc().c_str(), pkg_name.c_str());
    log.Printf("========================================================================\n");

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) {
        log.Printf("[ERROR] Cannot open kernel driver.\n");
        return 1;
    }
    byte_info_req info{};
    if (!cli.GetInfo(info)) return 1;

    const int32_t pid = byte_mem::Client::FindPidByPackage(pkg_name.c_str());
    if (pid <= 0) { log.Printf("[ERROR] %s not running.\n", pkg_name.c_str()); return 1; }
    cli.SetTargetPid(pid);

    const auto maps = ReadProcMaps(pid);
    ModuleCluster ue5{};
    if (!ResolveRealModuleCluster(maps, "libUnreal.so", ue5)) {
        log.Printf("[ERROR] libUnreal.so not found.\n"); return 1;
    }
    AttachElfPtLoadBss(cli, maps, info.page_size, ue5);

    std::vector<MemoryRegionBuf> rw_regs;
    for (const auto& seg : ue5.writable_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
    }

    ReconState st{};
    DynamicFNameResolver fnames;
    GObjMeta gobj{};
    if (!fnames.Discover(cli, rw_regs, ue5.base, ue5.bss_end, st) ||
        !DiscoverGUObjectArray(cli, rw_regs, ue5.base, ue5.bss_end, gobj, st)) {
        log.Printf("[ERROR] Failed to discover FNamePool or GUObjectArray.\n");
        return 1;
    }
    log.Printf("[OK] PID=%d libUnreal=0x%llx FName=0x%llX GUObj=0x%llX(Num=%d)\n",
               pid, static_cast<unsigned long long>(ue5.base),
               static_cast<unsigned long long>(st.rva_fname_blocks),
               static_cast<unsigned long long>(st.rva_guobj), gobj.num_el);

    uint64_t gworld = 0, plevel = 0, pc = 0, local_pawn = 0;
    std::vector<std::pair<std::string, uint64_t>> attr_enums;
    std::unordered_map<int64_t, std::string> best_attr_enum_map;
    std::string best_attr_enum_name;

    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));
    uint64_t cls_world = 0, cls_enum = 0;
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
                byte_batch_item it{};
                it.target_addr = objs[bi + k];
                it.user_buf = reinterpret_cast<uint64_t>(&hdrs[k]);
                it.size = sizeof(RawMini);
                batch.push_back(it);
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch[k].status != 0) continue;
                uint64_t rc = 0; uint32_t nidx = 0;
                std::memcpy(&rc, hdrs[k].b + st.uobj_cls, 8);
                std::memcpy(&nidx, hdrs[k].b + st.uobj_name, 4);
                const uint64_t c = byte_mem::Client::UntagUserPtr(rc);
                if (!IsValidPtr(c)) continue;

                bool is_w = (cls_world != 0 && c == cls_world);
                bool is_e = (cls_enum != 0 && c == cls_enum);
                if (!is_w && !is_e) {
                    const std::string cnm = ObjName(cli, fnames, c, st.uobj_name);
                    if (cnm == "World") { cls_world = c; is_w = true; }
                    else if (cnm == "Enum" || cnm == "UserDefinedEnum") {
                        if (cnm == "Enum") cls_enum = c;
                        is_e = true;
                    }
                }
                if (is_w && gworld == 0) {
                    const uint64_t w = objs[bi + k];
                    uint64_t lvl = 0, gi = 0, lp_arr = 0, lp0 = 0, cand_pc = 0;
                    if (cli.Read<uint64_t>(w + st.world_persistent_lvl, lvl) && IsValidPtr(lvl) &&
                        cli.Read<uint64_t>(w + st.world_owning_gi, gi) && IsValidPtr(gi) &&
                        cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(gi) + st.gi_local_players, lp_arr) && IsValidPtr(lp_arr) &&
                        cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp_arr), lp0) && IsValidPtr(lp0) &&
                        cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp0) + st.lp_player_controller, cand_pc) && IsValidPtr(cand_pc)) {
                        gworld = w;
                        plevel = byte_mem::Client::UntagUserPtr(lvl);
                        pc = byte_mem::Client::UntagUserPtr(cand_pc);
                        st.map_name = fnames.Get(cli, nidx);
                    }
                } else if (is_e) {
                    const std::string enm = fnames.Get(cli, nidx);
                    const std::string elo = ToLowerStr(enm);
                    if (elo.find("attr") != std::string::npos || elo.find("damage") != std::string::npos ||
                        elo.find("parttype") != std::string::npos || elo.find("bodypart") != std::string::npos) {
                        attr_enums.emplace_back(enm, objs[bi + k]);
                    }
                }
            }
        }
    }

    log.Printf("[OK] GWorld=0x%llx ('%s') PLevel=0x%llx PC=0x%llx | Matched %zu Attribute/Damage UEnums\n",
               static_cast<unsigned long long>(gworld), st.map_name.c_str(),
               static_cast<unsigned long long>(plevel), static_cast<unsigned long long>(pc),
               attr_enums.size());

    log.Printf("\n=== ATTRIBUTE / DAMAGE UENUM DISCOVERY ===\n");
    for (const auto& kv : attr_enums) {
        std::vector<std::pair<int64_t, std::string>> entries;
        if (!ReadUeEnumEntries(cli, fnames, kv.second, entries)) continue;
        log.Printf("  UEnum %-44s (count=%zu)\n", kv.first.c_str(), entries.size());
        const std::string lo = ToLowerStr(kv.first);
        if (lo.find("attr") != std::string::npos && entries.size() > best_attr_enum_map.size()) {
            best_attr_enum_name = kv.first;
            best_attr_enum_map.clear();
            for (const auto& e : entries) best_attr_enum_map[e.first] = e.second;
        }
        if (entries.size() >= 10) {
            for (size_t i = 0; i < std::min<size_t>(entries.size(), 40U); ++i) {
                log.Printf("      [%4lld] %s\n", static_cast<long long>(entries[i].first), entries[i].second.c_str());
            }
        }
    }
    if (!best_attr_enum_name.empty()) {
        log.Printf("[OK] Selected primary Attribute Enum: '%s' (%zu entries)\n",
                   best_attr_enum_name.c_str(), best_attr_enum_map.size());
    }

    Vec3d local_pos{};
    if (IsValidPtr(pc)) {
        uint64_t lp = 0;
        if (cli.Read<uint64_t>(pc + st.pc_ack_pawn, lp) && IsValidPtr(lp)) {
            local_pawn = byte_mem::Client::UntagUserPtr(lp);
            uint64_t lr = 0;
            if (cli.Read<uint64_t>(local_pawn + st.actor_root_comp, lr) && IsValidPtr(lr)) {
                double d[3] = {};
                if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(lr) + st.scene_rel_loc, d, sizeof(d))) {
                    local_pos = { d[0], d[1], d[2] };
                }
            }
        }
    }

    uint64_t boss_monster = 0, any_monster = 0;
    if (IsValidPtr(plevel)) {
        struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
        if (cli.Read(plevel + st.level_actors, arr) && IsValidPtr(arr.data) && arr.cnt > 0 && arr.cnt <= 32768) {
            const int32_t rn = std::min<int32_t>(arr.cnt, 4096);
            std::vector<uint64_t> aptrs(static_cast<size_t>(rn), 0ULL);
            if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(arr.data), aptrs.data(),
                            static_cast<uint32_t>(aptrs.size() * 8U))) {
                log.Printf("\n=== LIVE MONSTERS IN PERSISTENTLEVEL (Inherits MHMonsterBase) ===\n");
                for (uint64_t ap : aptrs) {
                    ap = byte_mem::Client::UntagUserPtr(ap);
                    if (!IsValidPtr(ap) || ap == local_pawn) continue;
                    const uint64_t ac = ObjClass(cli, ap, st.uobj_cls);
                    if (!IsValidPtr(ac) || !InheritsFrom(cli, fnames, ac, st, "MHMonsterBase")) continue;
                    const std::string cnm = ObjName(cli, fnames, ac, st.uobj_name);
                    std::string mid = ReadUeFString(cli, ap + 0x0C68ULL, 32);
                    std::string arch = ReadUeFString(cli, ap + 0x0C90ULL, 32);
                    uint8_t is_boss = 0, is_small = 0;
                    cli.Read<uint8_t>(ap + 0x0CA0ULL, is_boss);
                    cli.Read<uint8_t>(ap + 0x138CULL, is_small);
                    double dm = -1.0;
                    uint64_t rt = 0;
                    if (cli.Read<uint64_t>(ap + st.actor_root_comp, rt) && IsValidPtr(rt)) {
                        double d[3] = {};
                        if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(rt) + st.scene_rel_loc, d, sizeof(d)) &&
                            std::isfinite(d[0])) {
                            dm = std::sqrt((d[0] - local_pos.x) * (d[0] - local_pos.x) +
                                           (d[1] - local_pos.y) * (d[1] - local_pos.y) +
                                           (d[2] - local_pos.z) * (d[2] - local_pos.z)) * 0.01;
                        }
                    }
                    log.Printf("  Monster 0x%llx Class=%-28s ID='%s' Arch='%s' Boss=%u Small=%u Dist=%.1fm\n",
                               static_cast<unsigned long long>(ap), cnm.c_str(),
                               mid.c_str(), arch.c_str(), is_boss, is_small, dm);
                    if (!any_monster) any_monster = ap;
                    if (is_boss && !boss_monster) boss_monster = ap;
                }
            }
        }
    }

    if (IsValidPtr(local_pawn)) {
        uint64_t attr_c = 0, atk_c = 0, mod_c = 0, shd_c = 0, cr1_c = 0, waux_c = 0, lmesh = 0;
        cli.Read<uint64_t>(local_pawn + 0x1028ULL, attr_c);
        cli.Read<uint64_t>(local_pawn + 0x1038ULL, atk_c);
        cli.Read<uint64_t>(local_pawn + 0x1128ULL, mod_c);
        cli.Read<uint64_t>(local_pawn + 0x10D0ULL, shd_c);
        cli.Read<uint64_t>(local_pawn + 0x0FF8ULL, cr1_c);
        cli.Read<uint64_t>(local_pawn + 0x10C8ULL, waux_c);
        cli.Read<uint64_t>(local_pawn + st.char_mesh, lmesh);

        DumpAllPropsAndLiveVals(cli, fnames, attr_c, "LOCAL.AttributeComponent (+0x1028)", st, log);
        DumpAttributeFloatArray(cli, attr_c, 0x0898U, 1424U, "LOCAL ReplicatedAttributeCollection", best_attr_enum_map, log);
        DumpAttributeFloatArray(cli, attr_c, 0x1ED8U, 1424U, "LOCAL AttributeCollection", best_attr_enum_map, log);

        DumpAllPropsAndLiveVals(cli, fnames, atk_c,  "LOCAL.ArashiPlayerAttackComponent (+0x1038)", st, log);
        DumpAllPropsAndLiveVals(cli, fnames, mod_c,  "LOCAL.MHTsModifierComponent (+0x1128)", st, log);
        DumpAllPropsAndLiveVals(cli, fnames, shd_c,  "LOCAL.MHActorShieldComponent (+0x10D0)", st, log);
        DumpAllPropsAndLiveVals(cli, fnames, cr1_c,  "LOCAL.MHCombatResourceManagementComponent (+0x0FF8)", st, log);
        DumpAllPropsAndLiveVals(cli, fnames, waux_c, "LOCAL.MHTsWeaponAuxiliaryComponent (+0x10C8)", st, log);

        if (IsValidPtr(lmesh)) {
            lmesh = byte_mem::Client::UntagUserPtr(lmesh);
            std::vector<uint8_t> mb(0x1000, 0U);
            for (size_t o = 0; o < mb.size(); o += 0x400) cli.ReadRaw(lmesh + o, mb.data() + o, 0x400);
            log.Printf("\n=== LOCAL MESH (DKMasterComponent 0x%llx) BONEARRAY PROBE ===\n",
                       static_cast<unsigned long long>(lmesh));
            int found = 0;
            for (uint32_t o = 0x580U; o + 16U <= static_cast<uint32_t>(mb.size()) && found < 10; o += 8U) {
                uint64_t d = 0; int32_t c = 0, mx = 0;
                std::memcpy(&d, mb.data() + o, 8);
                std::memcpy(&c, mb.data() + o + 8, 4);
                std::memcpy(&mx, mb.data() + o + 12, 4);
                if (IsValidPtr(d) && c >= 25 && c <= 600 && mx >= c && mx <= 1024) {
                    double b0[10] = {};
                    cli.ReadRaw(byte_mem::Client::UntagUserPtr(d), b0, sizeof(b0));
                    const double qn = b0[0]*b0[0] + b0[1]*b0[1] + b0[2]*b0[2] + b0[3]*b0[3];
                    log.Printf("  Mesh+0x%03X: data=0x%llx cnt=%d max=%d | dbl_qnorm=%.3f T=(%.1f,%.1f,%.1f)\n",
                               o, static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(d)),
                               c, mx, std::isfinite(qn) ? qn : -1.0,
                               std::isfinite(b0[4]) ? b0[4] : 0.0,
                               std::isfinite(b0[5]) ? b0[5] : 0.0,
                               std::isfinite(b0[6]) ? b0[6] : 0.0);
                    found++;
                }
            }
        }
    }

    const uint64_t target_mon = boss_monster ? boss_monster : any_monster;
    if (IsValidPtr(target_mon)) {
        uint64_t mattr = 0, mpart = 0, matk = 0, mcfg = 0;
        cli.Read<uint64_t>(target_mon + 0x1300ULL, mattr);
        cli.Read<uint64_t>(target_mon + 0x1250ULL, mpart);
        cli.Read<uint64_t>(target_mon + 0x12D0ULL, matk);
        cli.Read<uint64_t>(target_mon + 0x1308ULL, mcfg);

        DumpAllPropsAndLiveVals(cli, fnames, mattr, "MONSTER.MHMonsterAttributeComponent (+0x1300)", st, log);
        DumpAttributeFloatArray(cli, mattr, 0x0898U, 1424U, "MONSTER ReplicatedAttributeCollection", best_attr_enum_map, log);
        DumpAttributeFloatArray(cli, mattr, 0x1ED8U, 1424U, "MONSTER AttributeCollection", best_attr_enum_map, log);

        DumpAllPropsAndLiveVals(cli, fnames, mpart, "MONSTER.MonsterBreakablePartComponent (+0x1250)", st, log);
        DumpAllPropsAndLiveVals(cli, fnames, matk,  "MONSTER.ArashiMonsterAttackComponent (+0x12D0)", st, log);
        DumpAllPropsAndLiveVals(cli, fnames, mcfg,  "MONSTER.AttackConfig (+0x1308)", st, log);
    }

    log.Printf("\n========================================================================\n");
    log.Printf("  Recon v1.2 Complete -> %s\n", out_report.c_str());
    log.Printf("========================================================================\n");
    return 0;
}
