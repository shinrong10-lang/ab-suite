// BYTE Engineering — Monster Hunter Outlanders (UE5.5 ARM64) Deep Combat & Native UFunction Recon v1.4
// Strictly 100% READ-ONLY (Zero Memory Writes, Zero .text Patches).
// Dumps:
//  1. Full MHAttributeComponent (0x0000..0x9C00) float slabs & every occurrence of Atk/Def/MaxHP/HP/Stam
//  2. CombatSnapshot (+0x03F0) & DamageComputationArgumentCache (+0x0250) struct reflection + live values
//  3. Auto-calibrated UFunction::Func -> EXACT native ARM64 libUnreal.so RVAs + prologues for all
//     Damage, Attribute, Invincible, SuperArmor, PartBreak, Weapon Charge/Gauge, & Track/Teleport UFunctions
//  4. Live Monsters across ALL UWorld::Levels (+0x188) with Boss/Small flags, AttrComp, and HP/MaxHP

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
#include <unordered_set>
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
    return u >= mod_base && u < mod_end && (u & 0x3ULL) == 0ULL;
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
    uint64_t text_start = 0, text_end = 0;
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
            if (seg.IsExec()) {
                mc.has_exec = true;
                if (mc.text_start == 0 || seg.start < mc.text_start) mc.text_start = seg.start;
                if (seg.end > mc.text_end) mc.text_end = seg.end;
            }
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
    uint64_t BlocksVa() const { return blocks_va_; }

    bool Discover(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                  uint64_t mod_base, uint64_t mod_end) {
        int best_score = 0;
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
                for (uint32_t hsz : {2U, 4U}) {
                    if (sample[hsz] == 'N' && sample[hsz + 1] == 'o' && sample[hsz + 2] == 'n' && sample[hsz + 3] == 'e') {
                        size_t pb = 0;
                        const bool hbp = ContainsBytes(sample, 256, "ByteProperty", &pb);
                        if (!hbp && !ContainsBytes(sample, 256, "IntProperty")) continue;
                        uint16_t h0 = 0; std::memcpy(&h0, sample, 2);
                        uint32_t sh = 6U;
                        for (uint32_t cand : {6U, 1U, 2U, 5U}) { if (((h0 >> cand) & 0x3FFU) == 4U) { sh = cand; break; } }
                        uint32_t strd = (hbp && pb >= hsz && (pb - hsz) == 8U) ? 4U : 2U;
                        if (200 > best_score) {
                            best_score = 200;
                            blocks_va_ = reg.start + off + blk_delta;
                            cur_block_ = cur_blk; hdr_bytes_ = hsz; len_shift_ = sh; stride_ = strd;
                            ready_ = true;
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
        if (len == 0 || len > 120U) return "";
        std::string out; out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[hdr_bytes_ + i]);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 120U; ++i) {
                uint16_t wc = 0; std::memcpy(&wc, buf + hdr_bytes_ + i * 2, 2);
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
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> cache_;
};

struct GObjMeta {
    uint64_t objs_va = 0, objs_ptr = 0;
    int32_t num_el = 0, num_ch = 0;
    uint32_t chunk_sz = 65536, stride = 24;
};

struct ReflLayout {
    uint64_t uobj_cls = 0x10ULL;
    uint64_t uobj_outer = 0x18ULL;
    uint64_t uobj_name = 0x20ULL;
    uint32_t super_off = 0x40U;
    uint32_t child_props_off = 0x50U;
    uint32_t ff_class_off = 0x08U;
    uint32_t ff_cls_name_off = 0x00U;
    uint32_t ff_next_off = 0x18U;
    uint32_t ff_name_off = 0x20U;
    uint32_t fp_offset_off = 0x60U;
    uint32_t fp_struct_off = 0x90U; // FStructProperty::Struct (auto-calibrated)
    uint32_t ufunc_exec_off = 0U;   // UFunction::Func (auto-calibrated)
};

static std::string ObjName(const byte_mem::Client& cli, DynamicFNameResolver& fn, uint64_t obj, uint64_t noff) {
    if (!IsValidPtr(obj)) return "";
    uint32_t fi = 0;
    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(obj) + noff, fi)) return "";
    return fn.Get(cli, fi);
}

static uint64_t ObjPtrAt(const byte_mem::Client& cli, uint64_t obj, uint64_t off) {
    if (!IsValidPtr(obj)) return 0ULL;
    uint64_t p = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(obj) + off, p)) return 0ULL;
    p = byte_mem::Client::UntagUserPtr(p);
    return IsValidPtr(p) ? p : 0ULL;
}

static bool DiscoverGUObjectArray(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                                  uint64_t mod_base, uint64_t mod_end, GObjMeta& meta) {
    for (const auto& reg : regs) {
        if (reg.size < 0x40) continue;
        for (size_t off = 0; off + 32 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }
            uint64_t objs = 0, pa = 0;
            std::memcpy(&objs, reg.data.data() + off, 8);
            std::memcpy(&pa, reg.data.data() + off + 8, 8);
            if (!IsHeapPtr(objs, mod_base, mod_end)) continue;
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
            meta.objs_va = reg.start + off;
            meta.objs_ptr = byte_mem::Client::UntagUserPtr(objs);
            meta.num_el = ne; meta.num_ch = nc; meta.chunk_sz = csz_found; meta.stride = 24U;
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

struct PropInfo {
    std::string name, type, owner;
    uint32_t off = 0;
    uint64_t raw_prop = 0;
};

static std::vector<PropInfo> CollectProps(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                          uint64_t cls_ptr, const ReflLayout& rl, int max_depth = 8) {
    std::vector<PropInfo> out;
    std::set<std::string> seen_n;
    std::set<uint64_t> seen_c;
    uint64_t cur_c = byte_mem::Client::UntagUserPtr(cls_ptr);
    for (int d = 0; d < max_depth && IsValidPtr(cur_c) && seen_c.insert(cur_c).second; ++d) {
        const std::string own = ObjName(cli, fn, cur_c, rl.uobj_name);
        if (own == "Object" || own.empty()) break;
        uint64_t head = ObjPtrAt(cli, cur_c, rl.child_props_off);
        std::set<uint64_t> seen_f;
        for (int step = 0; step < 512 && IsValidPtr(head) && seen_f.insert(head).second; ++step) {
            uint8_t b[0xB0] = {};
            if (!cli.ReadRaw(head, b, sizeof(b))) break;
            uint64_t fcls = 0, nxt = 0; uint32_t fi = 0, po = 0;
            std::memcpy(&fcls, b + rl.ff_class_off, 8);
            std::memcpy(&nxt,  b + rl.ff_next_off, 8);
            std::memcpy(&fi,   b + rl.ff_name_off, 4);
            std::memcpy(&po,   b + rl.fp_offset_off, 4);
            const std::string pnm = fn.Get(cli, fi);
            if (!pnm.empty() && pnm != "None" && po < 0x20000U && seen_n.insert(pnm).second) {
                PropInfo pi{};
                pi.name = pnm; pi.owner = own; pi.off = po; pi.raw_prop = head;
                fcls = byte_mem::Client::UntagUserPtr(fcls);
                if (IsValidPtr(fcls)) {
                    uint32_t tf = 0;
                    if (cli.Read<uint32_t>(fcls + rl.ff_cls_name_off, tf)) pi.type = fn.Get(cli, tf);
                }
                out.push_back(std::move(pi));
            }
            head = byte_mem::Client::UntagUserPtr(nxt);
        }
        cur_c = ObjPtrAt(cli, cur_c, rl.super_off);
    }
    return out;
}

static uint64_t ResolveStructFromStructProp(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                            uint64_t fprop, const ReflLayout& rl) {
    uint8_t b[0xC0] = {};
    if (!cli.ReadRaw(fprop, b, sizeof(b))) return 0ULL;
    for (uint32_t o = 0x70U; o + 8U <= sizeof(b); o += 8U) {
        uint64_t cand = 0; std::memcpy(&cand, b + o, 8);
        cand = byte_mem::Client::UntagUserPtr(cand);
        if (!IsValidPtr(cand)) continue;
        const std::string cn = ObjName(cli, fn, ObjPtrAt(cli, cand, rl.uobj_cls), rl.uobj_name);
        if (cn == "ScriptStruct" || cn == "UserDefinedStruct") return cand;
    }
    return 0ULL;
}

static void DumpStructLive(DualLog& log, const byte_mem::Client& cli, DynamicFNameResolver& fn,
                           const char* title, uint64_t struct_cls, uint64_t inst_va, const ReflLayout& rl) {
    const auto props = CollectProps(cli, fn, struct_cls, rl, 6);
    log.Printf("\n--- [%s] Struct='%s' @ 0x%llx (%zu props) ---\n",
               title, ObjName(cli, fn, struct_cls, rl.uobj_name).c_str(),
               static_cast<unsigned long long>(inst_va), props.size());
    for (const auto& p : props) {
        if (p.type == "FloatProperty") {
            float v = 0; cli.Read<float>(inst_va + p.off, v);
            log.Printf("  +0x%04X %-38s (float)  = %.4f\n", p.off, p.name.c_str(), v);
        } else if (p.type == "DoubleProperty") {
            double v = 0; cli.Read<double>(inst_va + p.off, v);
            log.Printf("  +0x%04X %-38s (double) = %.4f\n", p.off, p.name.c_str(), v);
        } else if (p.type == "IntProperty" || p.type == "UInt32Property") {
            int32_t v = 0; cli.Read<int32_t>(inst_va + p.off, v);
            log.Printf("  +0x%04X %-38s (int32)  = %d\n", p.off, p.name.c_str(), v);
        } else if (p.type == "BoolProperty") {
            uint8_t v = 0; cli.Read<uint8_t>(inst_va + p.off, v);
            log.Printf("  +0x%04X %-38s (bool)   = 0x%02X\n", p.off, p.name.c_str(), v);
        } else if (p.type == "ObjectProperty") {
            uint64_t v = ObjPtrAt(cli, inst_va, p.off);
            log.Printf("  +0x%04X %-38s (ObjPtr) = 0x%llx (%s)\n",
                       p.off, p.name.c_str(), static_cast<unsigned long long>(v),
                       v ? ObjName(cli, fn, ObjPtrAt(cli, v, rl.uobj_cls), rl.uobj_name).c_str() : "NULL");
        } else if (p.type == "ArrayProperty") {
            struct { uint64_t d; int32_t c; int32_t m; } a{};
            cli.Read(inst_va + p.off, a);
            log.Printf("  +0x%04X %-38s (TArray) = cnt=%d max=%d data=0x%llx\n",
                       p.off, p.name.c_str(), a.c, a.m, static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(a.d)));
        } else {
            log.Printf("  +0x%04X %-38s (%s)\n", p.off, p.name.c_str(), p.type.c_str());
        }
    }
}

static bool IsInterestingFuncOwnerOrName(const std::string& own_lo, const std::string& fn_lo) {
    // High-signal owner classes
    if (own_lo.find("mhattribute") != std::string::npos ||
        own_lo.find("arashinative") != std::string::npos ||
        own_lo.find("arashiplayerattack") != std::string::npos ||
        own_lo.find("arashimonsterattack") != std::string::npos ||
        own_lo.find("breakablepart") != std::string::npos ||
        own_lo.find("mhweaponstrategy") != std::string::npos ||
        own_lo.find("mhweaponauxiliary") != std::string::npos ||
        own_lo.find("mhcombatresource") != std::string::npos ||
        own_lo.find("mhactorshield") != std::string::npos ||
        own_lo.find("mhdodge") != std::string::npos ||
        own_lo.find("mhevade") != std::string::npos ||
        own_lo.find("mhtrack") != std::string::npos ||
        own_lo.find("mhfreehunt") != std::string::npos) {
        return true;
    }
    // High-signal function names on MH/Arashi classes
    const bool is_game_cls = (own_lo.find("mh") != std::string::npos || own_lo.find("arashi") != std::string::npos);
    if (!is_game_cls) return false;
    static const char* kFnKeys[] = {
        "damage", "invinc", "god", "superarmor", "flinch", "ailment", "blight",
        "breakpart", "partbreak", "breakable", "charge", "stamina", "spirit",
        "phial", "reload", "ammo", "attackspeed", "movespeed", "teleport",
        "track", "freehunt", "getattribute", "setattribute", "modifyattribute",
        "addattribute", "changeattribute", "ultimate", "combine", "evade", "dodge"
    };
    for (const char* k : kFnKeys) {
        if (fn_lo.find(k) != std::string::npos) return true;
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path = "";
    std::string pkg_name = "com.garena.game.mho";
    std::string out_path = "/data/local/tmp/.sys/offsets/.sys_mho_recon.txt";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) dev_path = argv[++i];
        else if (std::strcmp(argv[i], "--pkg") == 0 && i + 1 < argc) pkg_name = argv[++i];
        else if ((std::strcmp(argv[i], "--out") == 0 || std::strcmp(argv[i], "--out-report") == 0) && i + 1 < argc)
            out_path = argv[++i];
    }

    DualLog log;
    log.Open(out_path);
    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — MH Outlanders (UE5.5) Deep Combat & UFunction Recon v1.4\n");
    log.Printf("  Timestamp: %s | Package: %s\n", CurrentTimestampUtc().c_str(), pkg_name.c_str());
    log.Printf("========================================================================\n");

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) { log.Printf("[ERROR] Driver open failed.\n"); return 1; }
    byte_info_req info{};
    if (!cli.GetInfo(info)) return 1;
    const int32_t pid = byte_mem::Client::FindPidByPackage(pkg_name.c_str());
    if (pid <= 0) { log.Printf("[ERROR] %s not running.\n", pkg_name.c_str()); return 1; }
    cli.SetTargetPid(pid);

    const auto maps = ReadProcMaps(pid);
    ModuleCluster ue5{};
    if (!ResolveRealModuleCluster(maps, "libUnreal.so", ue5)) { log.Printf("[ERROR] libUnreal.so not found.\n"); return 1; }
    AttachElfPtLoadBss(cli, maps, info.page_size, ue5);
    log.Printf("[OK] PID=%d libUnreal=0x%llx .text=0x%llx..0x%llx .bss_end=0x%llx\n",
               pid, static_cast<unsigned long long>(ue5.base),
               static_cast<unsigned long long>(ue5.text_start),
               static_cast<unsigned long long>(ue5.text_end),
               static_cast<unsigned long long>(ue5.bss_end));

    std::vector<MemoryRegionBuf> rw_regs;
    for (const auto& seg : ue5.writable_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
    }

    DynamicFNameResolver fnames;
    GObjMeta gobj{};
    if (!fnames.Discover(cli, rw_regs, ue5.base, ue5.bss_end) ||
        !DiscoverGUObjectArray(cli, rw_regs, ue5.base, ue5.bss_end, gobj)) {
        log.Printf("[ERROR] Core FNamePool / GUObjectArray discovery failed.\n");
        return 1;
    }

    ReflLayout rl{};
    uint64_t gworld = 0, pc = 0, local_pawn = 0;
    {
        uint64_t gw_cand = 0;
        if (cli.Read<uint64_t>(ue5.base + 0x14413C58ULL, gw_cand) && IsHeapPtr(gw_cand, ue5.base, ue5.bss_end)) {
            gworld = byte_mem::Client::UntagUserPtr(gw_cand);
        } else {
            for (const auto& reg : rw_regs) {
                for (size_t off = 0; off + 8 <= reg.size && !gworld; off += 8) {
                    const uint32_t pg = static_cast<uint32_t>(off / reg.page_size);
                    if (!reg.page_valid[pg]) { off = (static_cast<size_t>(pg + 1) * reg.page_size) - 8; continue; }
                    uint64_t v = 0; std::memcpy(&v, reg.data.data() + off, 8);
                    if (!IsHeapPtr(v, ue5.base, ue5.bss_end)) continue;
                    uint64_t u = byte_mem::Client::UntagUserPtr(v);
                    if (ObjName(cli, fnames, ObjPtrAt(cli, u, rl.uobj_cls), rl.uobj_name) == "World") {
                        uint64_t gi = ObjPtrAt(cli, u, 0x1F8ULL);
                        if (gi) { gworld = u; break; }
                    }
                }
            }
        }
    }
    if (gworld) {
        uint64_t gi = ObjPtrAt(cli, gworld, 0x1F8ULL);
        uint64_t lpa = ObjPtrAt(cli, gi, 0x38ULL);
        uint64_t lp0 = ObjPtrAt(cli, lpa, 0x00ULL);
        pc = ObjPtrAt(cli, lp0, 0x30ULL);
        local_pawn = ObjPtrAt(cli, pc, 0x440ULL);
    }
    log.Printf("[OK] GWorld=0x%llx ('%s') LocalPawn=0x%llx ('%s')\n",
               static_cast<unsigned long long>(gworld), ObjName(cli, fnames, gworld, rl.uobj_name).c_str(),
               static_cast<unsigned long long>(local_pawn),
               local_pawn ? ObjName(cli, fnames, ObjPtrAt(cli, local_pawn, rl.uobj_cls), rl.uobj_name).c_str() : "NULL");

    // =========================================================================
    // SECTION 1: FULL MHAttributeComponent (0x0000..0x9C00) FLOAT SLAB SCAN!
    // =========================================================================
    if (local_pawn) {
        const uint64_t attr = ObjPtrAt(cli, local_pawn, 0x1028ULL);
        const uint64_t atk_comp = ObjPtrAt(cli, local_pawn, 0x1038ULL);
        const uint64_t wpn_aux = ObjPtrAt(cli, local_pawn, 0x10C8ULL);
        const uint64_t wpn_strat = wpn_aux ? ObjPtrAt(cli, wpn_aux, 0x00F8ULL) : 0ULL;

        if (attr) {
            log.Printf("\n=== [1] FULL MHAttributeComponent (0x%llx) SLAB & VALUE MAP (0x0000..0x9C00) ===\n",
                       static_cast<unsigned long long>(attr));
            std::vector<uint8_t> abuf(0x9C00U, 0U);
            for (size_t off = 0; off < abuf.size(); off += 0x400U) {
                cli.ReadRaw(attr + off, abuf.data() + off, 0x400U);
            }
            auto f_at = [&](uint32_t o) -> float {
                float v = 0.0f;
                if (o + 4U <= abuf.size()) std::memcpy(&v, abuf.data() + o, 4);
                return v;
            };
            const float ref_atk = f_at(0x1ED8U + 1U * 4U);
            const float ref_def = f_at(0x1ED8U + 2U * 4U);
            const float ref_mhp = f_at(0x1ED8U + 3U * 4U);
            const float ref_hp  = f_at(0x1ED8U + 241U * 4U);
            const float ref_stm = f_at(0x1ED8U + 322U * 4U);
            log.Printf("Reference @ +0x1ED8: Atk=%.2f Def=%.2f MaxHP=%.2f HP=%.2f Stam=%.2f\n",
                       ref_atk, ref_def, ref_mhp, ref_hp, ref_stm);

            // Check every 0x1640-byte slab starting from +0x0898
            log.Printf("\n[1A] Parallel 0x1640-byte Slabs in MHAttributeComponent:\n");
            for (uint32_t sbase = 0x0898U; sbase + 0x1640U <= abuf.size(); sbase += 0x1640U) {
                int nz = 0;
                for (uint32_t i = 0; i < 1424U; ++i) {
                    const float fv = f_at(sbase + i * 4U);
                    if (std::isfinite(fv) && std::fabs(fv) > 1e-4f && std::fabs(fv) < 1e7f) nz++;
                }
                log.Printf("  Slab +0x%04X..+0x%04X: non_zero=%4d | [1]Atk=%8.2f [2]Def=%8.2f [3]MaxHP=%8.2f [241]HP=%8.2f [322]Stam=%8.2f\n",
                           sbase, sbase + 0x1640U, nz,
                           f_at(sbase + 1U * 4U), f_at(sbase + 2U * 4U), f_at(sbase + 3U * 4U),
                           f_at(sbase + 241U * 4U), f_at(sbase + 322U * 4U));
            }

            // Scan ENTIRE 0x0000..0x9C00 for ANY float matching ref_atk / ref_def / ref_hp (outside +0x1ED8..+0x3518)
            log.Printf("\n[1B] Every Occurrence of Atk(%.1f) or Def(%.1f) or MaxHP(%.1f) in MHAttributeComponent (0x0000..0x9C00):\n",
                       ref_atk, ref_def, ref_mhp);
            int hits = 0;
            for (uint32_t o = 0x00C0U; o + 4U <= abuf.size() && hits < 120; o += 4U) {
                const float v = f_at(o);
                if (!std::isfinite(v)) continue;
                const bool m_atk = (ref_atk > 5.0f && std::fabs(v - ref_atk) < 0.05f);
                const bool m_def = (ref_def > 5.0f && std::fabs(v - ref_def) < 0.05f);
                const bool m_mhp = (ref_mhp > 20.0f && std::fabs(v - ref_mhp) < 0.05f && (o < 0x1ED8U || o >= 0x3518U));
                if (m_atk || m_def || m_mhp) {
                    const char* tag = m_atk ? "ATK" : (m_def ? "DEF" : "MHP");
                    log.Printf("  +0x%04X (%s) = %.4f  (neighbors: -4=%.2f +4=%.2f +8=%.2f)\n",
                               o, tag, v, f_at(o - 4U), f_at(o + 4U), f_at(o + 8U));
                    hits++;
                }
            }

            // Scan for Heap TArrays / TMaps / Pointers inside +0x3518..+0x9BF8
            log.Printf("\n[1C] Non-zero Pointer/TArray Candidates in +0x3518..+0x9BF8:\n");
            int phits = 0;
            for (uint32_t o = 0x3518U; o + 16U <= 0x9BF8U && phits < 50; o += 8U) {
                uint64_t p = 0; int32_t c = 0, m = 0;
                std::memcpy(&p, abuf.data() + o, 8);
                std::memcpy(&c, abuf.data() + o + 8, 4);
                std::memcpy(&m, abuf.data() + o + 12, 4);
                if (IsHeapPtr(p, ue5.base, ue5.bss_end) && c > 0 && c <= 2048 && m >= c && m <= 4096) {
                    log.Printf("  +0x%04X TArray/TMap data=0x%llx cnt=%d max=%d\n",
                               o, static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(p)), c, m);
                    phits++;
                }
            }

            // Reflect CombatSnapshot (+0x03F0)
            const auto attr_props = CollectProps(cli, fnames, ObjPtrAt(cli, attr, rl.uobj_cls), rl, 6);
            for (const auto& p : attr_props) {
                if (p.name == "CombatSnapshot") {
                    const uint64_t sc = ResolveStructFromStructProp(cli, fnames, p.raw_prop, rl);
                    if (sc) DumpStructLive(log, cli, fnames, "LOCAL.AttributeComponent.CombatSnapshot", sc, attr + p.off, rl);
                }
            }
        }

        // =========================================================================
        // SECTION 2: ArashiPlayerAttackComponent + WeaponStrategy Reflection
        // =========================================================================
        if (atk_comp) {
            const auto ap = CollectProps(cli, fnames, ObjPtrAt(cli, atk_comp, rl.uobj_cls), rl, 6);
            for (const auto& p : ap) {
                if (p.name == "DamageComputationArgumentCache") {
                    const uint64_t sc = ResolveStructFromStructProp(cli, fnames, p.raw_prop, rl);
                    if (sc) DumpStructLive(log, cli, fnames, "LOCAL.ArashiPlayerAttackComponent.DamageComputationArgumentCache", sc, atk_comp + p.off, rl);
                }
            }
        }
        if (wpn_strat) {
            DumpStructLive(log, cli, fnames, "LOCAL.CurrentWeaponStrategy", ObjPtrAt(cli, wpn_strat, rl.uobj_cls), wpn_strat, rl);
        }
    }

    // =========================================================================
    // SECTION 3: UFunction::Func AUTO-CALIBRATION + NATIVE libUnreal.so RVA TABLE
    // =========================================================================
    log.Printf("\n=== [3] NATIVE UFUNCTION ARM64 libUnreal.so RVA TABLE ===\n");
    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));

    uint64_t cls_ufunc = 0ULL;
    std::vector<uint64_t> sample_funcs;
    struct FuncHit { std::string owner, name; uint64_t func_obj; uint64_t exec_va; };
    std::vector<FuncHit> hits;

    struct RawMini { uint8_t b[0x30]; };
    std::vector<uint64_t> objs;
    std::vector<RawMini> hdrs(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    // Pass 1: find all interesting UFunctions + collect sample UFunctions for Func offset calibration
    std::vector<std::tuple<uint64_t, std::string, std::string>> cand_funcs;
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
                uint64_t rc = 0, ro_ptr = 0; uint32_t nidx = 0;
                std::memcpy(&rc, hdrs[k].b + rl.uobj_cls, 8);
                std::memcpy(&ro_ptr, hdrs[k].b + rl.uobj_outer, 8);
                std::memcpy(&nidx, hdrs[k].b + rl.uobj_name, 4);
                const uint64_t c = byte_mem::Client::UntagUserPtr(rc);
                if (!IsValidPtr(c)) continue;
                bool is_fn = (c == cls_ufunc);
                if (!is_fn && !cls_ufunc) {
                    if (ObjName(cli, fnames, c, rl.uobj_name) == "Function") { cls_ufunc = c; is_fn = true; }
                }
                if (!is_fn) continue;
                if (sample_funcs.size() < 48U) sample_funcs.push_back(objs[bi + k]);
                const uint64_t out_o = byte_mem::Client::UntagUserPtr(ro_ptr);
                if (!IsValidPtr(out_o)) continue;
                const std::string own = ObjName(cli, fnames, out_o, rl.uobj_name);
                const std::string fnm = fnames.Get(cli, nidx);
                if (own.empty() || fnm.empty()) continue;
                if (IsInterestingFuncOwnerOrName(ToLowerStr(own), ToLowerStr(fnm))) {
                    cand_funcs.emplace_back(objs[bi + k], own, fnm);
                }
            }
        }
    }

    // Calibrate UFunction::Func offset (pointer pointing inside libUnreal.so .text)
    uint32_t best_foff = 0U; int best_fcnt = 0;
    for (uint32_t fo = 0x80U; fo <= 0x120U; fo += 8U) {
        int good = 0;
        for (uint64_t fobj : sample_funcs) {
            uint64_t ep = 0;
            if (cli.Read<uint64_t>(fobj + fo, ep) && IsModPtr(ep, ue5.text_start, ue5.text_end)) good++;
        }
        if (good > best_fcnt) { best_fcnt = good; best_foff = fo; }
    }
    rl.ufunc_exec_off = best_foff;
    log.Printf("[OK] Calibrated UFunction::Func = +0x%X (%d/%zu in .text) | Matched %zu candidate UFunctions\n",
               best_foff, best_fcnt, sample_funcs.size(), cand_funcs.size());

    if (best_foff != 0U) {
        for (const auto& cf : cand_funcs) {
            uint64_t ep = 0;
            if (cli.Read<uint64_t>(std::get<0>(cf) + best_foff, ep) && IsModPtr(ep, ue5.text_start, ue5.text_end)) {
                hits.push_back(FuncHit{ std::get<1>(cf), std::get<2>(cf), std::get<0>(cf), byte_mem::Client::UntagUserPtr(ep) });
            }
        }
        std::sort(hits.begin(), hits.end(), [](const FuncHit& a, const FuncHit& b) {
            if (a.owner != b.owner) return a.owner < b.owner;
            return a.name < b.name;
        });
        log.Printf("Native UFunctions pointing into libUnreal.so .text (%zu, showing up to 220):\n", hits.size());
        const size_t lim = std::min<size_t>(hits.size(), 220U);
        for (size_t i = 0; i < lim; ++i) {
            uint32_t insns[4] = {};
            cli.ReadTextPatch(hits[i].exec_va, insns, sizeof(insns));
            log.Printf("  %-38s::%-36s rva=0x%08llX  [%08X %08X %08X %08X]\n",
                       hits[i].owner.c_str(), hits[i].name.c_str(),
                       static_cast<unsigned long long>(hits[i].exec_va - ue5.base),
                       insns[0], insns[1], insns[2], insns[3]);
        }
    }

    // =========================================================================
    // SECTION 4: LIVE MONSTERS ACROSS ALL UWorld::Levels (+0x188)
    // =========================================================================
    log.Printf("\n=== [4] LIVE MONSTERS ACROSS ALL UWorld::Levels ===\n");
    if (gworld) {
        double lpos[3] = {};
        if (local_pawn) {
            uint64_t lrt = ObjPtrAt(cli, local_pawn, 0x1D0ULL);
            if (lrt) cli.ReadRaw(lrt + 0x150ULL, lpos, sizeof(lpos));
        }
        std::vector<uint64_t> lvls;
        auto add_lv = [&](uint64_t lp) {
            lp = byte_mem::Client::UntagUserPtr(lp);
            if (IsValidPtr(lp) && std::find(lvls.begin(), lvls.end(), lp) == lvls.end()) lvls.push_back(lp);
        };
        add_lv(ObjPtrAt(cli, gworld, 0x30ULL));
        struct { uint64_t d; int32_t c; int32_t m; } la{};
        if (cli.Read(gworld + 0x188ULL, la) && IsValidPtr(la.d) && la.c > 0 && la.c <= 1024) {
            std::vector<uint64_t> lps(static_cast<size_t>(std::min<int32_t>(la.c, 256)), 0ULL);
            if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(la.d), lps.data(), static_cast<uint32_t>(lps.size() * 8U))) {
                for (uint64_t lp : lps) add_lv(lp);
            }
        }
        log.Printf("Levels scanned: %zu (UWorld::Levels.cnt=%d)\n", lvls.size(), la.c);
        std::unordered_set<uint64_t> seen_a;
        int mfound = 0;
        for (uint64_t lv : lvls) {
            struct { uint64_t d; int32_t c; int32_t m; } aa{};
            if (!cli.Read(lv + 0xA0ULL, aa) || !IsValidPtr(aa.d) || aa.c <= 0 || aa.c > 32768) continue;
            std::vector<uint64_t> aps(static_cast<size_t>(std::min<int32_t>(aa.c, 2048)), 0ULL);
            if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(aa.d), aps.data(), static_cast<uint32_t>(aps.size() * 8U))) continue;
            for (uint64_t ap : aps) {
                ap = byte_mem::Client::UntagUserPtr(ap);
                if (!IsValidPtr(ap) || ap == local_pawn || !seen_a.insert(ap).second) continue;
                const uint64_t cp = ObjPtrAt(cli, ap, rl.uobj_cls);
                if (!cp) continue;
                bool is_mon = false;
                uint64_t cur = cp;
                for (int h = 0; h < 12 && IsValidPtr(cur); ++h) {
                    const std::string sn = ObjName(cli, fnames, cur, rl.uobj_name);
                    if (sn == "MHMonsterBase" || sn == "MHMonster_C") { is_mon = true; break; }
                    if (sn == "Object" || sn == "Actor" || sn.empty()) break;
                    cur = ObjPtrAt(cli, cur, rl.super_off);
                }
                if (!is_mon) continue;
                uint8_t ib = 0, ism = 0;
                cli.Read<uint8_t>(ap + 0xCA0ULL, ib);
                cli.Read<uint8_t>(ap + 0x138CULL, ism);
                double mp[3] = {};
                uint64_t mrt = ObjPtrAt(cli, ap, 0x1D0ULL);
                if (mrt) cli.ReadRaw(mrt + 0x150ULL, mp, sizeof(mp));
                const double dist = std::sqrt((mp[0]-lpos[0])*(mp[0]-lpos[0]) + (mp[1]-lpos[1])*(mp[1]-lpos[1]) + (mp[2]-lpos[2])*(mp[2]-lpos[2])) * 0.01;
                uint64_t mat = ObjPtrAt(cli, ap, 0x1300ULL);
                float hp = 0, mhp = 0, matk = 0;
                if (mat) {
                    cli.Read<float>(mat + 0x1ED8ULL + 241U * 4ULL, hp);
                    cli.Read<float>(mat + 0x1ED8ULL + 3U * 4ULL, mhp);
                    cli.Read<float>(mat + 0x1ED8ULL + 1U * 4ULL, matk);
                }
                log.Printf("  Mon 0x%llx %-32s %5.1fm Boss=%u Small=%u Attr=0x%llx HP=%.1f/%.1f Atk=%.1f\n",
                           static_cast<unsigned long long>(ap), ObjName(cli, fnames, cp, rl.uobj_name).c_str(),
                           dist, ib, ism, static_cast<unsigned long long>(mat), hp, mhp, matk);
                mfound++;
            }
        }
        log.Printf("Total MHMonsterBase actors found: %d\n", mfound);
    }

    log.Printf("\n========================================================================\n");
    log.Printf("  Recon v1.4 Complete -> %s\n", out_path.c_str());
    log.Printf("========================================================================\n");
    return 0;
}
