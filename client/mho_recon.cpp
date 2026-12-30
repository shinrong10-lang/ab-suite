// BYTE Engineering — Monster Hunter Outlanders (UE5.5 ARM64) CombatSnapshot + ARM64 C++ Recon v1.5
// Strictly 100% READ-ONLY (Zero Memory Writes, Zero .text Patches).
// Dumps:
//  1. All Factor / CombatAttribute UEnums + EVERY non-zero float in CombatSnapshot (+0x03F0) & Backup (+0x9690)
//  2. First 2 live Modifier Container entries (+0x36A0..+0x9370) to reveal exact modifier struct layout
//  3. Auto-followed inner C++ ARM64 machine code (64 insns) of the 12 core Damage / Snapshot / PartBreak functions
//  4. Remaining UFunctions for Weapon Charge/Gauge, Dodge/Evade, SuperArmor, Ailment, BreakablePart & Track/Teleport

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
#include <tuple>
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

    bool Discover(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                  uint64_t mod_base, uint64_t mod_end) {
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
                uint64_t b0 = 0, b1 = 0;
                std::memcpy(&b0, reg.data.data() + off + blk_delta, 8);
                std::memcpy(&b1, reg.data.data() + off + blk_delta + 8, 8);
                if (!IsHeapPtr(b0, mod_base, mod_end) || !IsHeapPtr(b1, mod_base, mod_end) || b0 == b1) continue;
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
                        blocks_va_ = reg.start + off + blk_delta;
                        cur_block_ = cur_blk; hdr_bytes_ = hsz; len_shift_ = sh;
                        stride_ = (hbp && pb >= hsz && (pb - hsz) == 8U) ? 4U : 2U;
                        ready_ = true;
                        return true;
                    }
                }
            }
        }
        return false;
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

static std::string ObjName(const byte_mem::Client& cli, DynamicFNameResolver& fn, uint64_t obj) {
    if (!IsValidPtr(obj)) return "";
    uint32_t fi = 0;
    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(obj) + 0x20ULL, fi)) return "";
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

static bool ReadUeEnumEntries(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                              uint64_t enum_obj, std::vector<std::pair<int64_t, std::string>>& out) {
    out.clear();
    uint8_t eb[0x80] = {};
    if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(enum_obj), eb, sizeof(eb))) return false;
    for (uint32_t o = 0x30U; o + 16U <= sizeof(eb); o += 8U) {
        uint64_t d = 0; int32_t cnt = 0, mx = 0;
        std::memcpy(&d, eb + o, 8); std::memcpy(&cnt, eb + o + 8, 4); std::memcpy(&mx, eb + o + 12, 4);
        if (!IsValidPtr(d) || cnt < 3 || cnt > 4096 || mx < cnt || mx > 8192) continue;
        const int32_t rn = std::min<int32_t>(cnt, 2048);
        std::vector<uint8_t> raw(static_cast<size_t>(rn) * 16U, 0U);
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(d), raw.data(), static_cast<uint32_t>(raw.size()))) continue;
        std::vector<std::pair<int64_t, std::string>> tmp;
        for (int32_t i = 0; i < rn; ++i) {
            uint32_t fi = 0; int64_t val = 0;
            std::memcpy(&fi, raw.data() + static_cast<size_t>(i) * 16U, 4);
            std::memcpy(&val, raw.data() + static_cast<size_t>(i) * 16U + 8U, 8);
            const std::string nm = fn.Get(cli, fi);
            if (nm.find("::") != std::string::npos) tmp.emplace_back(val, nm);
        }
        if (tmp.size() >= 3U) { out = std::move(tmp); return true; }
    }
    return false;
}

static bool DecodeArm64BranchTarget(uint64_t pc, uint32_t insn, uint64_t& target, bool& is_bl) {
    const uint32_t op = insn >> 26;
    if (op == 0x25U || op == 0x05U) {
        int32_t imm26 = static_cast<int32_t>(insn & 0x03FFFFFFU);
        if (imm26 & 0x02000000) imm26 |= static_cast<int32_t>(0xFC000000U);
        target = pc + static_cast<int64_t>(imm26) * 4LL;
        is_bl = (op == 0x25U);
        return true;
    }
    return false;
}

static void DumpFuncCode(DualLog& log, const byte_mem::Client& cli, const ModuleCluster& ue5,
                         const std::string& label, uint64_t exec_va) {
    uint32_t insns[48] = {};
    if (!cli.ReadTextPatch(exec_va, insns, sizeof(insns))) {
        log.Printf("  [%s @ 0x%08llX] READ FAILED\n", label.c_str(), static_cast<unsigned long long>(exec_va - ue5.base));
        return;
    }
    log.Printf("\n[THUNK %s @ rva=0x%08llX]\n", label.c_str(), static_cast<unsigned long long>(exec_va - ue5.base));
    std::vector<uint64_t> bl_targets;
    size_t stop_at = 48;
    for (size_t i = 0; i < 48; ++i) {
        uint64_t tgt = 0; bool is_bl = false;
        if (DecodeArm64BranchTarget(exec_va + i * 4ULL, insns[i], tgt, is_bl) &&
            IsModPtr(tgt, ue5.text_start, ue5.text_end)) {
            if (is_bl || i > 4) bl_targets.push_back(tgt);
        }
        if (insns[i] == 0xD65F03C0U && i >= 2) { stop_at = i + 1; break; }
    }
    for (size_t i = 0; i < stop_at; i += 8) {
        log.Printf("  +0x%02zX:", i * 4);
        for (size_t j = 0; j < 8 && i + j < stop_at; ++j) log.Printf(" %08X", insns[i + j]);
        log.Printf("\n");
    }
    if (!bl_targets.empty()) {
        log.Printf("  BL/B targets:");
        std::vector<uint64_t> uniq;
        for (uint64_t t : bl_targets) {
            if (std::find(uniq.begin(), uniq.end(), t) == uniq.end()) {
                uniq.push_back(t);
                log.Printf(" 0x%08llX", static_cast<unsigned long long>(t - ue5.base));
            }
        }
        log.Printf("\n");
        // Follow the LAST BL/B target (in UE5 exec thunks, the actual native C++ call is the final BL after FFrame::StepCompiledIn!)
        const uint64_t inner = bl_targets.back();
        uint32_t iinsns[64] = {};
        if (cli.ReadTextPatch(inner, iinsns, sizeof(iinsns))) {
            log.Printf("  [INNER C++ @ rva=0x%08llX]\n", static_cast<unsigned long long>(inner - ue5.base));
            size_t istop = 64;
            for (size_t i = 0; i < 64; ++i) if (iinsns[i] == 0xD65F03C0U && i >= 4) { istop = i + 1; break; }
            for (size_t i = 0; i < istop; i += 8) {
                log.Printf("    +0x%02zX:", i * 4);
                for (size_t j = 0; j < 8 && i + j < istop; ++j) log.Printf(" %08X", iinsns[i + j]);
                log.Printf("\n");
            }
        }
    }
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
    log.Printf("  BYTE Engineering — MH Outlanders CombatSnapshot + ARM64 C++ Recon v1.5\n");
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

    std::vector<MemoryRegionBuf> rw_regs;
    for (const auto& seg : ue5.writable_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
    }

    DynamicFNameResolver fnames;
    GObjMeta gobj{};
    if (!fnames.Discover(cli, rw_regs, ue5.base, ue5.bss_end) ||
        !DiscoverGUObjectArray(cli, rw_regs, ue5.base, ue5.bss_end, gobj)) {
        log.Printf("[ERROR] Core discovery failed.\n");
        return 1;
    }

    uint64_t gworld = 0, local_pawn = 0, attr = 0;
    {
        uint64_t gw_cand = 0;
        if (cli.Read<uint64_t>(ue5.base + 0x14413C58ULL, gw_cand) && IsHeapPtr(gw_cand, ue5.base, ue5.bss_end))
            gworld = byte_mem::Client::UntagUserPtr(gw_cand);
    }
    if (gworld) {
        uint64_t gi = ObjPtrAt(cli, gworld, 0x1F8ULL);
        uint64_t lpa = ObjPtrAt(cli, gi, 0x38ULL);
        uint64_t lp0 = ObjPtrAt(cli, lpa, 0x00ULL);
        uint64_t pc = ObjPtrAt(cli, lp0, 0x30ULL);
        local_pawn = ObjPtrAt(cli, pc, 0x440ULL);
        attr = local_pawn ? ObjPtrAt(cli, local_pawn, 0x1028ULL) : 0ULL;
    }
    log.Printf("[OK] PID=%d libUnreal=0x%llx GWorld=0x%llx LocalPawn=0x%llx Attr=0x%llx\n",
               pid, static_cast<unsigned long long>(ue5.base),
               static_cast<unsigned long long>(gworld),
               static_cast<unsigned long long>(local_pawn),
               static_cast<unsigned long long>(attr));

    // Scan GUObjectArray for:
    //  A) ALL Factor / CombatAttribute UEnums
    //  B) The 12 golden combat UFunctions + remaining Weapon/Charge/Dodge/PartBreak/Track UFunctions
    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));

    uint64_t cls_enum = 0ULL, cls_ufunc = 0ULL;
    std::vector<std::pair<std::string, uint64_t>> factor_enums;
    std::map<std::string, uint64_t> golden_funcs;
    std::vector<std::tuple<std::string, std::string, uint64_t>> extra_funcs;

    static const std::set<std::string> kGolden = {
        "ArashiAttackUtils::ExecuteNativeDamageComputation",
        "ArashiAttackUtils::CreateCheatHealthDamageResult",
        "ArashiCombatAttributeSnapshotWrapper::GetAttributeValue",
        "ArashiDamageComputationParameter::PrepareDamageComputationParameters",
        "ArashiDamageComputationParameter::SumPartBreakFlatBonus",
        "ArashiNativeAdventurerAttackComponent::ApplyDirectDamageMotionValue",
        "ArashiNativeAdventurerAttackComponent::ApplyCombatScaling",
        "ArashiNativeAdventurerAttackComponent::ApplyEffectiveAttackConstVariable",
        "ArashiNativeMonsterAttackComponent::CalculateBreakablePartAttack",
        "ArashiNativeMonsterAttackComponent::PrepareAndComputeDamageAsVictim",
        "ArashiNativeMonsterAttackComponent::TakeHealthDamage",
        "MHAttributeComponent::ForkCombatSnapshot",
        "MHAttributeComponent::GetAttributeValue",
        "MHAttributeComponent::SetAttribute"
    };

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
                uint64_t rc = 0, ro_p = 0; uint32_t nidx = 0;
                std::memcpy(&rc, hdrs[k].b + 0x10, 8);
                std::memcpy(&ro_p, hdrs[k].b + 0x18, 8);
                std::memcpy(&nidx, hdrs[k].b + 0x20, 4);
                const uint64_t c = byte_mem::Client::UntagUserPtr(rc);
                if (!IsValidPtr(c)) continue;
                bool is_en = (c == cls_enum), is_fn = (c == cls_ufunc);
                if (!is_en && !is_fn) {
                    const std::string cn = ObjName(cli, fnames, c);
                    if (cn == "Enum") { cls_enum = c; is_en = true; }
                    else if (cn == "Function") { cls_ufunc = c; is_fn = true; }
                }
                if (is_en) {
                    const std::string nm = fnames.Get(cli, nidx);
                    const std::string lo = ToLowerStr(nm);
                    if (lo.find("factor") != std::string::npos ||
                        (lo.find("arashi") != std::string::npos && lo.find("attr") != std::string::npos)) {
                        factor_enums.emplace_back(nm, objs[bi + k]);
                    }
                } else if (is_fn) {
                    const uint64_t out_o = byte_mem::Client::UntagUserPtr(ro_p);
                    if (!IsValidPtr(out_o)) continue;
                    const std::string own = ObjName(cli, fnames, out_o);
                    const std::string fnm = fnames.Get(cli, nidx);
                    if (own.empty() || fnm.empty()) continue;
                    const std::string full = own + "::" + fnm;
                    if (kGolden.count(full)) {
                        uint64_t ep = 0;
                        if (cli.Read<uint64_t>(objs[bi + k] + 0xC8ULL, ep) && IsModPtr(ep, ue5.text_start, ue5.text_end)) {
                            golden_funcs[full] = byte_mem::Client::UntagUserPtr(ep);
                        }
                    } else {
                        const std::string olo = ToLowerStr(own), flo = ToLowerStr(fnm);
                        const bool want_owner =
                            olo.find("mhweaponstrategy") != std::string::npos ||
                            olo.find("mhweaponauxiliary") != std::string::npos ||
                            olo.find("mhcombatresource") != std::string::npos ||
                            olo.find("breakablepart") != std::string::npos ||
                            olo.find("mhcharacter") != std::string::npos ||
                            olo.find("mhdodge") != std::string::npos ||
                            olo.find("mhevade") != std::string::npos ||
                            olo.find("mhtrack") != std::string::npos ||
                            olo.find("mhfreehunt") != std::string::npos;
                        const bool want_name =
                            flo.find("charge") != std::string::npos ||
                            flo.find("break") != std::string::npos ||
                            flo.find("invinc") != std::string::npos ||
                            flo.find("superarmor") != std::string::npos ||
                            flo.find("ailment") != std::string::npos ||
                            flo.find("phial") != std::string::npos ||
                            flo.find("spirit") != std::string::npos ||
                            flo.find("reload") != std::string::npos ||
                            flo.find("dodge") != std::string::npos ||
                            flo.find("evade") != std::string::npos ||
                            flo.find("teleport") != std::string::npos ||
                            flo.find("track") != std::string::npos ||
                            flo.find("attackspeed") != std::string::npos ||
                            flo.find("movespeed") != std::string::npos;
                        if (want_owner && want_name) {
                            uint64_t ep = 0;
                            if (cli.Read<uint64_t>(objs[bi + k] + 0xC8ULL, ep) && IsModPtr(ep, ue5.text_start, ue5.text_end)) {
                                const uint64_t rva = byte_mem::Client::UntagUserPtr(ep) - ue5.base;
                                if (rva != 0x0BC8AFDCULL && rva != 0x0ED91E18ULL) { // skip generic BP/RPC thunks
                                    extra_funcs.emplace_back(own, fnm, byte_mem::Client::UntagUserPtr(ep));
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // SECTION 1: FACTOR UENUMS & COMBATSNAPSHOT (+0x03F0) / (+0x9690) LIVE DUMP
    // =========================================================================
    log.Printf("\n=== [1] FACTOR / COMBAT ATTRIBUTE UENUMS (%zu) ===\n", factor_enums.size());
    std::unordered_map<int64_t, std::string> factor_map;
    for (const auto& fe : factor_enums) {
        std::vector<std::pair<int64_t, std::string>> ents;
        ReadUeEnumEntries(cli, fnames, fe.second, ents);
        log.Printf("  UEnum %-48s (count=%zu)\n", fe.first.c_str(), ents.size());
        if (ToLowerStr(fe.first).find("factor") != std::string::npos && ents.size() >= 100 && ents.size() <= 400 && factor_map.empty()) {
            for (const auto& kv : ents) factor_map[kv.first] = kv.second;
            for (size_t i = 0; i < std::min<size_t>(ents.size(), 40U); ++i) {
                log.Printf("    [%3lld] %s\n", static_cast<long long>(ents[i].first), ents[i].second.c_str());
            }
        }
    }

    if (attr) {
        std::vector<uint8_t> abuf(0x9C00U, 0U);
        for (size_t off = 0; off < abuf.size(); off += 0x400U) cli.ReadRaw(attr + off, abuf.data() + off, 0x400U);
        auto dump_snap = [&](const char* tag, uint32_t base_off) {
            log.Printf("\n--- [%s @ MHAttributeComponent+0x%04X..+0x%04X] (non-zero floats) ---\n",
                       tag, base_off, base_off + 0x448U);
            int nz = 0;
            for (uint32_t i = 0; i < 274U; ++i) {
                float v = 0; std::memcpy(&v, abuf.data() + base_off + i * 4U, 4);
                if (std::isfinite(v) && std::fabs(v) > 1e-4f && std::fabs(v) < 1e8f) {
                    const char* nm = factor_map.count(i) ? factor_map[i].c_str() : "";
                    log.Printf("  fac[%3u] (+0x%04X) = %10.4f  %s\n", i, base_off + i * 4U, v, nm);
                    nz++;
                }
            }
            log.Printf("  Total non-zero in %s: %d\n", tag, nz);
        };
        dump_snap("CombatSnapshot", 0x03F0U);
        dump_snap("BackupSnapshot", 0x9690U);

        // Dump first 6 non-zero modifier TArray containers in +0x3518..+0x5000
        log.Printf("\n--- [MODIFIER CONTAINERS SAMPLE (+0x3518..+0x5000)] ---\n");
        int shown = 0;
        for (uint32_t o = 0x3518U; o + 16U <= 0x5000U && shown < 6; o += 8U) {
            uint64_t p = 0; int32_t c = 0, m = 0;
            std::memcpy(&p, abuf.data() + o, 8);
            std::memcpy(&c, abuf.data() + o + 8, 4);
            std::memcpy(&m, abuf.data() + o + 12, 4);
            if (!IsHeapPtr(p, ue5.base, ue5.bss_end) || c <= 0 || c > 64 || m < c || m > 256) continue;
            uint8_t mb[64] = {};
            cli.ReadRaw(byte_mem::Client::UntagUserPtr(p), mb, sizeof(mb));
            log.Printf("  Container +0x%04X (deltaFrom3518=0x%04X, /0x50=%u) data=0x%llx cnt=%d:\n",
                       o, o - 0x3518U, (o - 0x3518U) / 0x50U, static_cast<unsigned long long>(byte_mem::Client::UntagUserPtr(p)), c);
            log.Printf("    u32:");
            for (int k = 0; k < 16; ++k) { uint32_t u = 0; std::memcpy(&u, mb + k * 4, 4); log.Printf(" %08X", u); }
            log.Printf("\n    flt:");
            for (int k = 0; k < 16; ++k) {
                float f = 0; std::memcpy(&f, mb + k * 4, 4);
                if (std::isfinite(f) && std::fabs(f) > 1e-4f && std::fabs(f) < 1e7f) log.Printf(" [%d]=%.2f", k, f);
            }
            log.Printf("\n");
            shown++;
        }
    }

    // =========================================================================
    // SECTION 2: GOLDEN COMBAT FUNCTIONS (THUNK + INNER NATIVE C++ ARM64 CODE)
    // =========================================================================
    log.Printf("\n=== [2] GOLDEN COMBAT FUNCTIONS (THUNK + INNER C++ ARM64) (%zu) ===\n", golden_funcs.size());
    for (const auto& gf : golden_funcs) {
        DumpFuncCode(log, cli, ue5, gf.first, gf.second);
    }

    // =========================================================================
    // SECTION 3: WEAPON / CHARGE / DODGE / SUPERARMOR / PARTBREAK / TRACK UFUNCS
    // =========================================================================
    std::sort(extra_funcs.begin(), extra_funcs.end());
    log.Printf("\n=== [3] WEAPON / CHARGE / DODGE / SUPERARMOR / PARTBREAK / TRACK UFUNCS (%zu) ===\n", extra_funcs.size());
    for (const auto& ef : extra_funcs) {
        log.Printf("  %-38s::%-36s rva=0x%08llX\n",
                   std::get<0>(ef).c_str(), std::get<1>(ef).c_str(),
                   static_cast<unsigned long long>(std::get<2>(ef) - ue5.base));
    }

    log.Printf("\n========================================================================\n");
    log.Printf("  Recon v1.5 Complete -> %s\n", out_path.c_str());
    log.Printf("========================================================================\n");
    return 0;
}
