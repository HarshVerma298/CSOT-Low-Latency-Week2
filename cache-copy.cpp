// ============================================================================
//  cache_sim.stub.cpp — STARTING POINT for the Week-2 cache-sim challenge.
//
//  Copy this to `cache_sim.cpp`, then make it correct, then make it fast:
//      cp samples/cache_sim.stub.cpp cache_sim.cpp
//      cmake -B build -DCSOT_CACHE_SIM_SRC=cache_sim.cpp && cmake --build build -j
//      ./build/cache_sim_runner data/tiny.trace      # compare to data/tiny.stats.json
//
//  This stub COMPILES and RUNS but is INTENTIONALLY NOT A CORRECT SIMULATOR.
//  It counts reads/writes and treats every access as an L1 miss + L2 miss so
//  you can see the harness work end-to-end. Your job is to implement the real
//  two-level hierarchy from CACHE_SPEC.md so the seven counters match the
//  reference exactly — and then to make run() as fast as you can.
//
//  Everything must live in this ONE translation unit. The judge builds exactly
//  this file against its own main(); no extra .cpp, no custom CMake.
// ============================================================================

#include "cache_sim.hpp"

#include <vector>

using std::vector;

namespace {

class StubCacheSim final : public csot::CacheSim {

    static constexpr int L1_SETS = 64;
    static constexpr int L1_WAYS = 8;
    static constexpr int L2_SETS = 512;
    static constexpr int L2_WAYS = 8;
    static constexpr int L1_LINE_SIZE = 64;
    static constexpr int L2_LINE_SIZE = 64;
    static constexpr int L1_SIZE = L1_SETS * L1_WAYS ;
    static constexpr int L2_SIZE = L2_SETS * L2_WAYS ;
    static constexpr int L1_MASK = L1_SETS - 1;
    static constexpr int L2_MASK = L2_SETS - 1;

    vector<uint32_t> L1_cache;
    vector<uint8_t> L1_dirty;
    vector<uint8_t> L1_valid;
    vector<uint32_t> L1_lru;
    vector<uint32_t> L1_tag;

    vector<uint32_t> L2_cache;
    vector<uint8_t> L2_dirty;
    vector<uint8_t> L2_valid;
    vector<uint32_t> L2_lru;
    vector<uint32_t> L2_tag;

    uint32_t l1_set = L1_SETS;
    uint32_t l2_set = L2_SETS;
   


public:
    void on_init() override {
        // Allocate ALL state you will ever need here (tag arrays, LRU bits,
        // dirty bits, …). After on_init() returns, run() must not touch the
        // heap. See 04-zero-allocation.md.
        //
        // TODO: size and zero your L1 (64 sets x 8 ways) and L2 (512 sets x
        //       8 ways) structures. Geometry constants are in CACHE_SPEC.md §3.


        L1_cache.assign(L1_SIZE, 0);
        L1_dirty.assign(L1_SIZE, 0);
        L1_valid.assign(L1_SIZE, 0);
        L1_lru.assign(L1_SIZE, 0);
        L1_tag.assign(L1_SIZE, 0);

        L2_cache.assign(L2_SIZE, 0);
        L2_dirty.assign(L2_SIZE, 0);
        L2_valid.assign(L2_SIZE, 0);
        L2_lru.assign(L2_SIZE, 0);
        L2_tag.assign(L2_SIZE, 0);
    }

    uint32_t probe_L1(uint32_t address) {
        uint32_t block_address = address >> 6;
        l1_set = block_address & L1_MASK;
        uint32_t tag = block_address >> 6;

        for (uint32_t i = 0; i < L1_WAYS; ++i) {
            if (L1_valid[l1_set * L1_WAYS + i] && L1_tag[l1_set * L1_WAYS + i] == tag) {
                return i;
            }
        }
        return -1;

    }

    void touch_L1(uint32_t way){
        uint32_t old=L1_lru[way + l1_set*L1_WAYS];
        for (uint32_t i = 0; i < L1_WAYS; ++i) {
            if (L1_lru[ i + l1_set*L1_WAYS] >old) {
                L1_lru[ i + l1_set*L1_WAYS]--;
            }
        }
        L1_lru[way + l1_set*L1_WAYS] = L1_WAYS - 1;
    }

    void touch_L2(uint32_t way){
        uint32_t old=L2_lru[way + l2_set*L2_WAYS];
        for (uint32_t i = 0; i < L2_WAYS; ++i) {
            if (L2_lru[ i + l2_set*L2_WAYS] >old) {
                L2_lru[ i + l2_set*L2_WAYS]--;
            }
        }
        L2_lru[way + l2_set*L2_WAYS] = L2_WAYS - 1;
    }
    uint32_t probe_L2(uint32_t address) {
        uint32_t block_address = address >> 6;
        l2_set = block_address & L2_MASK;
        uint32_t tag = block_address >> 9;

        for (uint32_t i = 0; i < L2_WAYS; ++i) {
            if (L2_valid[l2_set * L2_WAYS + i] && L2_tag[l2_set * L2_WAYS + i] == tag) {
              
                return i;
            }
        }
        return -1;

    }

    uint32_t victim_L1() {
        for (uint32_t i = 0; i < L1_WAYS; ++i) {
            if (!L1_valid[i + l1_set*L1_WAYS]) {
                return i + l1_set*L1_WAYS;
            }
        }

        for (uint32_t i = 0; i < L1_WAYS; ++i) {
            if (L1_lru[i + l1_set*L1_WAYS] == 0) {
                return i + l1_set*L1_WAYS;
            }
        }
        return -1;

    }

    uint32_t victim_L2() {
        for (uint32_t i = 0; i < L2_WAYS; ++i) {
            if (!L2_valid[i + l2_set*L2_WAYS]) {
                return i + l2_set*L2_WAYS;
            }
        }
        for (uint32_t i = 0; i < L2_WAYS; ++i) {
            if (L2_lru[i + l2_set*L2_WAYS] == 0) {
                return i + l2_set*L2_WAYS;
            }
        }
        return -1;
    }

    


    

    csot::CacheStats run(const csot::MemAccess* acc, std::size_t n) override {
        csot::CacheStats s{};

        for (std::size_t i = 0; i < n; ++i) {
            const csot::MemAccess& a = acc[i];

            if (a.is_write) {
                ++s.writes;
            } else {
                ++s.reads;
            }
            uint32_t block_address = a.address >> 6;

            // TODO: replace this placeholder with the real CACHE_SPEC.md §5
            //       per-access algorithm:
            //         1. probe L1 (set = (addr >> 6) & 63, tag = addr >> 12)
            //         2. on L1 miss, probe L2 (set = (addr >> 6) & 511)
            //         3. write-allocate fills, true LRU per set
            //         4. write-back dirty victims; count dirty L2->memory
            //            evictions in dirty_writebacks
            //
            // The placeholder below is WRONG on purpose (it never hits).

            uint32_t l1_index = probe_L1(a.address);
            if (l1_index != -1) {
                ++s.l1_hits;
                if (a.is_write) {
                    L1_dirty[l1_set * L1_WAYS + l1_index] = 1;
                }
                touch_L1(l1_index);
                continue;
            }
            ++s.l1_misses;

            uint32_t l2_index = probe_L2(a.address);
            if (l2_index != -1) {
                ++s.l2_hits;
                if (a.is_write) {
                    L2_dirty[l2_index + l2_set*L2_WAYS] = 1;
                }
                touch_L2(l2_index);
            }
            else{
                ++s.l2_misses;
                uint32_t l2_victim = victim_L2();
                if (L2_valid[l2_victim] && L2_dirty[l2_victim]) {
                    ++s.dirty_writebacks;
                }
                L2_valid[l2_victim] = 1;
                L2_dirty[l2_victim] = 0;
                L2_tag[l2_victim] = block_address >> 9;
                touch_L2(l2_victim - l2_set*L2_WAYS);
            }

            uint32_t l1_victim = victim_L1();
            if (L1_valid[l1_victim] && L1_dirty[l1_victim]) {
                uint32_t victim_tag = L1_tag[l1_victim];
                uint32_t bv = (victim_tag << 6) | l1_set;
                uint32_t l2_wb_index = probe_L2(bv << 6);
                if (l2_wb_index != -1) {
                    L2_dirty[l2_set * L2_WAYS + l2_wb_index] = 1;
                } else {
                    uint32_t l2_victim_wb = victim_L2();
                    if (L2_valid[l2_victim_wb] && L2_dirty[l2_victim_wb]) {
                        ++s.dirty_writebacks;
                    }
                    L2_valid[l2_victim_wb] = 1;
                    L2_dirty[l2_victim_wb] = 1;
                    L2_tag[l2_victim_wb] = bv >> 9;
                    touch_L2(l2_victim_wb - l2_set*L2_WAYS);
                }
            }
            L1_valid[l1_victim] = 1;
            L1_dirty[l1_victim] = a.is_write;
            L1_tag[l1_victim] = block_address >> 6;
            touch_L1(l1_victim - l1_set*L1_WAYS);
        }

        return s;
    }
};

}  // namespace

extern "C" csot::CacheSim* create_cache_sim() {
    return new StubCacheSim();
}
