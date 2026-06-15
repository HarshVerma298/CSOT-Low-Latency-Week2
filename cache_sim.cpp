// ============================================================================
//  cache_sim.cpp — Week-2 cache simulator
// ============================================================================

#include "cache_sim.hpp"

#include <vector>

using std::vector;

namespace {

static constexpr int WAYS = 8;
static constexpr uint32_t MISS = UINT32_MAX;

template <int SETS, int TAG_SHIFT>
struct Level {
    static constexpr int SIZE = SETS * WAYS;
    static constexpr int SET_MASK = SETS - 1;

    vector<uint8_t> dirty;
    vector<uint8_t> valid;
    vector<uint32_t> lru;
    vector<uint32_t> tag;

    void init() {
        dirty.assign(SIZE, 0);
        valid.assign(SIZE, 0);
        lru.assign(SIZE, 0);
        tag.assign(SIZE, 0);
    }

    static uint32_t set_index(uint32_t block_address) {
        return block_address & SET_MASK;
    }

    static uint32_t tag_value(uint32_t block_address) {
        return block_address >> TAG_SHIFT;
    }

    static uint32_t base_index(uint32_t block_address) {
        return set_index(block_address) << 3;
    }

    uint32_t probe(uint32_t block_address) const {
        const uint32_t base = base_index(block_address);
        const uint32_t t = tag_value(block_address);
        for (uint32_t w = 0; w < WAYS; ++w) {
            if (valid[base + w] && tag[base + w] == t) {
                return w;
            }
        }
        return MISS;
    }

    uint32_t probe_at(uint32_t base, uint32_t t) const {
        for (uint32_t w = 0; w < WAYS; ++w) {
            if (valid[base + w] && tag[base + w] == t) {
                return w;
            }
        }
        return MISS;
    }

    uint32_t pick_victim(uint32_t base) const {
        for (uint32_t w = 0; w < WAYS; ++w) {
            if (!valid[base + w]) {
                return base + w;
            }
        }
        uint32_t victim = base;
        uint32_t min_lru = lru[base];
        for (uint32_t w = 1; w < WAYS; ++w) {
            if (lru[base + w] < min_lru) {
                min_lru = lru[base + w];
                victim = base + w;
            }
        }
        return victim;
    }

    void touch(uint32_t base, uint32_t way, uint32_t& global_lru) {
        lru[base + way] = global_lru++;
    }

    void set_dirty(uint32_t base, uint32_t way) {
        dirty[base + way] = 1;
    }
};

struct CacheHierarchy {
    Level<64, 6> l1;
    Level<512, 9> l2;
    uint32_t global_lru = 0;

    void init() {
        l1.init();
        l2.init();
        global_lru = 0;
    }
};

struct CacheSimImpl final : public csot::CacheSim {
    CacheHierarchy cache;

    void on_init() override {
        cache.init();
    }

    csot::CacheStats run(const csot::MemAccess* acc, std::size_t n) override {
        csot::CacheStats s{};
        auto& l1 = cache.l1;
        auto& l2 = cache.l2;
        uint32_t& global_lru = cache.global_lru;

        for (std::size_t idx = 0; idx < n; ++idx) {
            const csot::MemAccess& a = acc[idx];

            s.writes += a.is_write;
            s.reads += !a.is_write;

            const uint32_t block_address = static_cast<uint32_t>(a.address >> 6);
            const uint32_t l1_base = l1.base_index(block_address);
            const uint32_t l2_base = l2.base_index(block_address);
            const uint32_t t1 = l1.tag_value(block_address);
            const uint32_t t2 = l2.tag_value(block_address);
            const uint32_t l1_set = l1.set_index(block_address);

            const uint32_t l1_way = l1.probe(block_address);

            if (l1_way != MISS) [[likely]] {
                ++s.l1_hits;
                l1.touch(l1_base, l1_way, global_lru);
                if (a.is_write) {
                    l1.set_dirty(l1_base, l1_way);
                }
                continue;
            }

            ++s.l1_misses;

            const uint32_t l2_way = l2.probe(block_address);

            if (l2_way != MISS) {
                ++s.l2_hits;
                l2.touch(l2_base, l2_way, global_lru);
                if (a.is_write) {
                    l2.set_dirty(l2_base, l2_way);
                }
            } else {
                ++s.l2_misses;

                const uint32_t l2_victim = l2.pick_victim(l2_base);
                if (l2.valid[l2_victim] && l2.dirty[l2_victim]) {
                    ++s.dirty_writebacks;
                }
                l2.valid[l2_victim] = 1;
                l2.dirty[l2_victim] = 0;
                l2.tag[l2_victim] = t2;
                l2.touch(l2_base, l2_victim - l2_base, global_lru);
            }

            const uint32_t l1_victim = l1.pick_victim(l1_base);

            if (l1.valid[l1_victim] && l1.dirty[l1_victim]) {
                const uint32_t bv = (l1.tag[l1_victim] << 6) | l1_set;
                const uint32_t s2v = bv & Level<512, 9>::SET_MASK;
                const uint32_t t2v = bv >> 9;
                const uint32_t l2v_base = s2v << 3;

                const uint32_t l2_wb_way = l2.probe_at(l2v_base, t2v);

                if (l2_wb_way != MISS) {
                    l2.dirty[l2v_base + l2_wb_way] = 1;
                } else {
                    const uint32_t l2_victim_wb = l2.pick_victim(l2v_base);
                    if (l2.valid[l2_victim_wb] && l2.dirty[l2_victim_wb]) {
                        ++s.dirty_writebacks;
                    }
                    l2.valid[l2_victim_wb] = 1;
                    l2.dirty[l2_victim_wb] = 1;
                    l2.tag[l2_victim_wb] = t2v;
                    l2.touch(l2v_base, l2_victim_wb - l2v_base, global_lru);
                }
            }

            l1.valid[l1_victim] = 1;
            l1.dirty[l1_victim] = a.is_write;
            l1.tag[l1_victim] = t1;
            l1.touch(l1_base, l1_victim - l1_base, global_lru);
        }

        return s;
    }
};

}  // namespace

extern "C" csot::CacheSim* create_cache_sim() {
    return new CacheSimImpl();
}
