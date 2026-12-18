// Copies of guest buffers kept across submits (games/p5r/OPTIMIZACION.md, session 7). Every submit copied each vertex
// buffer, index buffer and uniform/storage block it binds into the upload ring again, though on P5R's 3D title 72% of
// the vertex bytes, 97% of the index bytes and 88% of the block bytes were the same as their last copy
// (NX_UPLOAD_STATS): ~25 MB a frame through memcpy into uncached memory, a fifth of the render thread on the tablet.
//
// Here a copy outlives its submit, in blocks of host-visible memory of their own, keyed by the guest address with the
// size and a hash of the bytes: a later submit that binds the same bytes (the hash, which reads them once, is several
// times cheaper than the copy) binds that copy. Changed bytes get a new copy; the old one is freed once every submit
// that read it has retired, and copies no submit asked for in a while go the same way. Within a submit, nvn_dedup.cpp
// still answers repeats first.
// Only bytes seen unchanged by kStableSeen submits in a row get a copy here: the first version cached everything, and
// the blocks rewritten every frame (~900 a frame on the title) churned a first-fit allocator over thousands of free
// ranges: 10.6 fps against 12.6 without the cache. Copies come from power-of-two size classes now (O(1)). NX_BUFFER_CACHE=1: on (off by default until measured).
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "nvn_draw_state.h"
#include "platform.h"

namespace nx::nvn {
uint64_t hash_memory(const uint8_t* p, uint64_t size);  // nvn_sampler.cpp
uint64_t frame_recording_serial();                     // nvn_frames.cpp
}  // namespace nx::nvn

namespace nx::nvn::replay {

using namespace nx::vk;

namespace {

constexpr uint64_t kBlock = 16ull << 20;  // bytes per memory block
constexpr uint64_t kAlign = 256;          // every copy: the largest buffer offset alignment Vulkan allows
constexpr uint64_t kMaxCopy = 4ull << 20; // larger ranges stay in the ring (one copy per submit)
constexpr uint64_t kStaleSubmits = 600;   // a copy no submit bound for this long is freed (~200 frames)
constexpr uint32_t kStableSeen = 2;       // the same bytes this many times in a row before they get a copy here
constexpr uint64_t kSeenGap = 6;          // "in a row": at most this many submits apart (P5R: 3 submits a frame)
constexpr uint32_t kClasses = 15;         // copy sizes 256 B << class, up to 4 MB

struct Block {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint8_t* ptr = nullptr;
    uint64_t used = 0;  // carved so far (bump), in size-class slots
};
std::vector<Block> g_blocks;
struct Slot {
    uint32_t block;
    uint64_t offset;
};
std::vector<Slot> g_free[kClasses];  // free slots per size class

// Bytes not cached yet: how many submits in a row they were the same (address -> size, hash, count).
struct Seen {
    uint64_t size = 0, hash = 0;
    uint32_t count = 0;
    uint64_t submit = 0;  // g_submits when last seen
    uint64_t retry = 0;
    uint32_t changes = 0;
};
std::unordered_map<const uint8_t*, Seen> g_seen;

struct Entry {
    uint64_t size = 0, padded = 0, hash = 0;
    uint32_t block = 0;
    uint64_t offset = 0;
    uint32_t size_class = 0;  // the allocation: one slot of that class
    uint64_t serial = 0;             // the last submit that bound it (frees wait for it to retire)
    uint64_t seen = 0;               // g_submits then (copies unbound for kStaleSubmits are freed)
};
std::unordered_map<const uint8_t*, Entry> g_entries;

struct Retired {
    uint64_t serial;
    Slot slot;
    uint32_t size_class;
};
std::vector<Retired> g_retired;
uint64_t g_used = 0;     // bytes allocated
uint64_t g_submits = 0;  // cache_begin_submit calls
uint64_t g_budget = 0;
bool g_allocation_failed = false;
bool g_pressure = false;
// After a failed allocation, no new space appears until cache_begin_submit.
// Only skip new admissions with an equally strict or larger prefix.
uint64_t g_blocked[kClasses];

struct {
    uint64_t hits = 0, hit_bytes = 0, misses = 0, miss_bytes = 0, hash_ns = 0, full = 0, evicted = 0, wrong = 0;
    uint64_t dynamic_skips = 0, dynamic_bytes = 0;
    uint64_t bypass = 0, bypass_bytes = 0;
    uint64_t unstable = 0;  // asked for, not stable yet: copied into the ring
} g_stats_cache;

// 2: large static geometry only. Avoid hashing per-draw uniforms and tiny buffers.
int cache_mode() {
    static const int mode = [] {
        const char* e = std::getenv("NX_BUFFER_CACHE");
        return e && e[0] == '2' ? 2 : e && e[0] == '1' ? 1 : 0;
    }();
    return mode;
}
bool on() { return cache_mode() != 0; }

uint64_t budget() {
    if (!g_budget) {
        long mb = std::getenv("NX_BUFFER_CACHE_MB") ? std::atol(std::getenv("NX_BUFFER_CACHE_MB")) : 128;
        g_budget = uint64_t(std::clamp(mb, 16l, 1024l)) << 20;
    }
    return g_budget;
}

bool add_block() {
    if (g_allocation_failed || (g_blocks.size() + 1) * kBlock > budget()) return false;
    VkDevice d = vk_device();
    Block b;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = kBlock;
    bi.usage = kUploadUsage;
    if (p_vkCreateBuffer(d, &bi, nullptr, &b.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req{};
    p_vkGetBufferMemoryRequirements(d, b.buffer, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = upload_memory_type(req.memoryTypeBits);  // as the upload ring
    void* p = nullptr;
    if (p_vkAllocateMemory(d, &ai, nullptr, &b.memory) != VK_SUCCESS || p_vkBindBufferMemory(d, b.buffer, b.memory, 0) ||
        p_vkMapMemory(d, b.memory, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS) {
        p_vkDestroyBuffer(d, b.buffer, nullptr);
        if (b.memory) p_vkFreeMemory(d, b.memory, nullptr);
        log("nvn: buffer cache: no memory for another %llu MB block", (unsigned long long)(kBlock >> 20));
        g_allocation_failed = true;  // no more tries
        return false;
    }
    b.ptr = static_cast<uint8_t*>(p);
    g_blocks.push_back(std::move(b));
    return true;
}

uint32_t size_class(uint64_t bytes) {
    uint32_t c = 0;
    while ((kAlign << c) < bytes) c++;
    return c;
}

uint64_t class_bytes(uint32_t c) { return kAlign << c; }

void retire(const Entry& e) {
    g_retired.push_back({e.serial, {e.block, e.offset}, e.size_class});
}

// Copies no submit bound lately, retired (their memory comes back once those submits are done).
void evict_stale(uint64_t age) {
    for (auto it = g_entries.begin(); it != g_entries.end();)
        if (it->second.seen + age < g_submits) {
            retire(it->second);
            g_stats_cache.evicted++;
            it = g_entries.erase(it);
        } else {
            ++it;
        }
}

// Search the tails of all blocks, including those skipped by a trimmed vertex range.
bool alloc(uint32_t c, Slot& out, uint64_t prefix) {
    const uint64_t bytes = class_bytes(c);
    for (uint32_t k = c; k < kClasses; ++k) {
        auto& slots = g_free[k];
        for (size_t i = slots.size(); i && slots.size() - i < 8; --i) {
            Slot slot = slots[i - 1];
            if (slot.offset + class_bytes(k) - bytes < prefix) continue;
            slots[i - 1] = slots.back();
            slots.pop_back();
            // Split a larger retired slot, keeping the upper half for prefix headroom.
            for (uint32_t part = k; part > c; --part) {
                g_free[part - 1].push_back(slot);
                slot.offset += class_bytes(part - 1);
            }
            out = slot;
            return true;
        }
    }
    if (prefix > kBlock - bytes) return false;
    for (size_t i = g_blocks.size(); i; --i) {
        Block& block = g_blocks[i - 1];
        if (kBlock - block.used < bytes + prefix) continue;
        block.used += bytes;
        out = {uint32_t(i - 1), kBlock - block.used};
        return true;
    }
    if (!add_block()) return false;
    g_blocks.back().used = bytes;
    out = {uint32_t(g_blocks.size() - 1), kBlock - bytes};
    return true;
}

}  // namespace

void cache_begin_submit() {
    if (!on()) return;
    const uint64_t done = async_gpu() ? frame_completed() : UINT64_MAX;  // synchronous: every submit was waited for
    for (auto& limit : g_blocked) limit = UINT64_MAX;
    ++g_submits;
    // Retire cold entries under pressure. The serial check below still protects in-flight reads.
    if (g_submits % 16 == 0 && g_pressure) {
        evict_stale(30);
        g_pressure = false;
    } else if (g_submits % 64 == 0) {
        evict_stale(kStaleSubmits);
    }
    size_t kept = 0;
    for (const Retired& r : g_retired)
        if (r.serial <= done) {
            g_free[r.size_class].push_back(r.slot);
            g_used -= class_bytes(r.size_class);
        } else {
            g_retired[kept++] = r;
        }
    g_retired.resize(kept);
    if (g_submits % 64 == 0) {
        for (auto it = g_seen.begin(); it != g_seen.end();)  // candidates not seen lately
            it = it->second.submit + kStaleSubmits < g_submits ? g_seen.erase(it) : std::next(it);
    }
}

bool cache_upload(const uint8_t* p, uint64_t size, uint64_t padded, uint64_t align, Upload& out, uint64_t prefix) {
    if (prefix && (prefix >= kBlock || padded > kBlock - prefix)) return false;
    if (!on() || !p || !size || padded > kMaxCopy || align > kAlign) return false;
    if (cache_mode() == 2 &&
        (size < 4096 || (g_upload_kind != kUploadVertex && g_upload_kind != kUploadIndex))) return false;
    const uint32_t cls = size_class(padded);
    auto it = g_entries.find(p);
    // A bypass always copies fresh guest bytes to the ring. Never skip validation of a hit.
    if (it == g_entries.end() && (prefix >= g_blocked[cls] || prefix > kBlock - class_bytes(cls))) {
        ++g_stats_cache.bypass;
        g_stats_cache.bypass_bytes += size;
        return false;
    }
    // A repeatedly rewritten range should use the ordinary ring. This is admission
    // control only: an existing entry ALWAYS goes through the full hash below.
    static const bool adaptive = [] {
        const char* v = std::getenv("NX_MALI_ADAPTIVE");
        return v && v[0] == '1';
    }();
    const bool watch = adaptive && cache_mode() == 2;
    Seen* candidate = nullptr;
    if (watch && it == g_entries.end()) {
        candidate = &g_seen[p];
        if (g_submits < candidate->retry) {
            ++g_stats_cache.dynamic_skips;
            g_stats_cache.dynamic_bytes += size;
            return false;
        }
    }
    const uint64_t t0 = plat::monotonic_ns();
    uint64_t h = hash_memory(p, size);  // whole 8-byte words: the last size % 8 bytes go in here
    for (uint64_t k = size & ~7ull; k < size; k++) h = (h ^ p[k]) * 0x100000001B3ull;
    g_stats_cache.hash_ns += plat::monotonic_ns() - t0;
    const uint64_t serial = frame_recording_serial();
    if (it != g_entries.end()) {
        Entry& e = it->second;
        if (e.size == size && e.padded == padded && e.hash == h) {
            if (e.offset < prefix) return false;
            // NX_BUFFER_CACHE_VERIFY=1: every hit compared with the guest bytes (slow: the copy is uncached memory).
            static const bool verify = std::getenv("NX_BUFFER_CACHE_VERIFY") != nullptr;
            if (verify && std::memcmp(g_blocks[e.block].ptr + e.offset, p, size) != 0) {
                static int said = 0;
                if (said++ < 20) log("nvn: buffer cache: a hit differs from the guest bytes (%llu bytes at %p)",
                                     (unsigned long long)size, (const void*)p);
                g_stats_cache.wrong++;
                return false;  // use the ring instead of returning a known stale copy
            }
            e.serial = std::max(e.serial, serial), e.seen = g_submits;
            g_stats_cache.hits++, g_stats_cache.hit_bytes += padded;
            out = {g_blocks[e.block].buffer, e.offset, g_blocks[e.block].ptr + e.offset};
            return true;
        }
        retire(e);  // read by the submits up to e.serial: freed after them
        g_entries.erase(it);
    }
    // Not cached: a copy here only once the bytes stayed the same for kStableSeen submits in a row.
    Seen& seen = candidate ? *candidate : g_seen[p];
    const bool recent = seen.count && seen.submit + kSeenGap >= g_submits;
    if (recent && seen.size == size && seen.hash == h) {
        seen.count += seen.submit != g_submits;
        seen.changes = 0;
    } else {
        // Two changes on separate submits, then bypass six submits. Reset
        // stability so re-admission requires two fresh full hashes.
        if (watch && recent && seen.submit != g_submits && ++seen.changes >= 2) {
            seen.retry = g_submits + 7;
            seen.count = seen.changes = 0;
            seen.submit = g_submits;
            return false;
        }
        if (!recent) seen.changes = 0;
        seen.count = 1;
    }
    seen.size = size, seen.hash = h, seen.submit = g_submits;
    if (seen.count < kStableSeen) {
        g_stats_cache.unstable++;
        return false;  // the ring
    }
    Slot slot;
    if (!alloc(cls, slot, prefix)) {
        g_blocked[cls] = std::min(g_blocked[cls], prefix);
        g_pressure = true;
        g_stats_cache.full++;
        return false;  // the ring then, as before
    }
    g_seen.erase(p);
    g_used += class_bytes(cls);
    uint8_t* dst = g_blocks[slot.block].ptr + slot.offset;
    frame_guest_read(p, size, kReadCache);
    std::memcpy(dst, p, size);
    if (padded > size) std::memset(dst + size, 0, padded - size);
    g_entries[p] = {size, padded, h, slot.block, slot.offset, cls, serial, g_submits};
    g_stats_cache.misses++, g_stats_cache.miss_bytes += padded;
    out = {g_blocks[slot.block].buffer, slot.offset, dst};
    return true;
}

void cache_log() {
    auto& s = g_stats_cache;
    if (s.hits + s.misses + s.full + s.unstable)
        log("nvn: buffer cache: %llu hits (%.1f MB not copied), %llu copies (%.1f MB), %llu not stable, %llu full, "
            "%llu evicted; hashing %.1f ms; %zu copies kept in %.1f of %zu MiB%s",
            (unsigned long long)s.hits, double(s.hit_bytes) / 1e6, (unsigned long long)s.misses,
            double(s.miss_bytes) / 1e6, (unsigned long long)s.unstable, (unsigned long long)s.full,
            (unsigned long long)s.evicted,
            double(s.hash_ns) / 1e6, g_entries.size(), double(g_used) / (1 << 20), size_t(g_blocks.size() * kBlock >> 20),
            s.wrong ? "; HITS THAT DIFFER (NX_BUFFER_CACHE_VERIFY)" : "");
    if (s.dynamic_skips)
        log("nvn: buffer cache: dynamic bypass %llu hashes (%.1f MB), fresh ring copies",
            (unsigned long long)s.dynamic_skips, double(s.dynamic_bytes) / 1e6);
    if (s.bypass)
        log("nvn: buffer cache: %llu hashes skipped (%.1f MB), budget %llu MiB",
            (unsigned long long)s.bypass, double(s.bypass_bytes) / 1e6, (unsigned long long)(budget() >> 20));
    s = {};
}

}  // namespace nx::nvn::replay
