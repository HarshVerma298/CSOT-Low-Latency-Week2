# Week 2 — Cache Simulator

CSoT'26 Low Latency Track. A fast, correct two-level cache simulator submitted as a single `cache_sim.cpp`. Spec: `[CACHE_SPEC.md](./CACHE_SPEC.md)`.

## Directory structure

```
project_week2/
├── CMakeLists.txt
├── .gitignore
├── README.md
├── CACHE_SPEC.md
├── TROUBLESHOOTING.md
├── cache_sim.cpp              ← submitted simulator (single translation unit)
├── include/
│   └── cache_sim.hpp          ← frozen ABI (unchanged)
├── harness/
│   └── main.cpp               ← local runner (not uploaded to judge)
├── samples/
│   └── cache_sim.stub.cpp     ← original skeleton
├── data/
│   ├── gen_trace.py
│   ├── tiny.trace
│   ├── tiny.stats.json
│   └── large.trace            ← gitignored, generated locally
└── tools/
    └── plot_cache.py
```

Only `cache_sim.cpp` is uploaded to the judge. Everything else is scaffolding for local build, correctness checks, and trace generation.

## Build and run

```bash
cmake -B build -DCSOT_CACHE_SIM_SRC=cache_sim.cpp
cmake --build build -j

# Correctness gate (must match data/tiny.stats.json exactly)
diff <(./build/cache_sim_runner data/tiny.trace 2>/dev/null) data/tiny.stats.json

# Local throughput on a large trace
python3 data/gen_trace.py --accesses 5000000 --seed 42 --out data/large.trace
./build/cache_sim_runner data/large.trace
```

To mirror the judge toolchain locally:

```bash
cmake -B build-judge -DCSOT_JUDGE_BUILD=ON -DCSOT_CACHE_SIM_SRC=cache_sim.cpp
cmake --build build-judge -j
```

## Results

### Judge (`c7i.xlarge`)

Submitted to [csot-low-latency.devclub.in](https://csot-low-latency.devclub.in/):


| Metric      | Value                         |
| ----------- | ----------------------------- |
| Rank        | **#18** / 21                  |
| Run time    | 3,812,975,227 ns (~3.81 s)    |
| Throughput  | **26.23 M acc/s**             |
| Score       | 105.3                         |
| Correctness | Pass (public + hidden traces) |


### Local (`data/large.trace`, 5 M accesses)


| Metric     | Value             |
| ---------- | ----------------- |
| Run time   | ~193 ms           |
| Throughput | **25.95 M acc/s** |


## `cache_sim.cpp` implementation

The simulator implements the frozen two-level hierarchy from `[CACHE_SPEC.md](./CACHE_SPEC.md)`: L1 (32 KiB, 8-way, 64 sets), L2 (256 KiB, 8-way, 512 sets), 64-byte lines, true LRU, write-back + write-allocate at both levels.

### Code structure

Everything lives in an anonymous namespace inside the single translation unit:

```
Level<SETS, TAG_SHIFT>     — per-level cache state and helpers
CacheHierarchy             — holds Level<64,6> l1, Level<512,9> l2, global_lru
CacheSimImpl : CacheSim    — on_init() + run(); exported via create_cache_sim()
```

### `Level<SETS, TAG_SHIFT>` — SoA cache state


| Level | `SETS` | `TAG_SHIFT` | Slots (`SETS × 8`) |
| ----- | ------ | ----------- | ------------------ |
| L1    | 64     | 6           | 512                |
| L2    | 512    | 9           | 4096               |


Each level stores four flat `std::vector` arrays, indexed by `base + way` where `base = (block_address & SET_MASK) << 3`:


| Array     | Purpose                                  |
| --------- | ---------------------------------------- |
| `tag[]`   | Block tag (`block_address >> TAG_SHIFT`) |
| `valid[]` | Line present in this slot                |
| `dirty[]` | Write-back dirty bit                     |
| `lru[]`   | Recency stamp for LRU replacement        |


Key helpers on `Level`:

- `probe(block_address)` — scan 8 ways for a tag match; return way index or `UINT32_MAX`
- `probe_at(base, tag)` — same scan but with precomputed base/tag (used on L1→L2 writeback)
- `pick_victim(base)` — return first invalid slot, else the slot with the lowest `lru[]` stamp
- `touch(base, way, global_lru)` — assign `lru[base+way] = global_lru++`
- `set_dirty(base, way)` — mark line dirty

All arrays are allocated once in `Level::init()` (called from `CacheHierarchy::init()` in `on_init()`). `run()` does no heap allocation.

### LRU — global timestamp counter

A single `uint32_t global_lru` in `CacheHierarchy` increments on every touch across both levels. The victim in a set is the way with the smallest stamp.

### Hot-path access flow (`CacheSimImpl::run`)

For each `MemAccess`:

1. **Count and address** — increment `reads`/`writes`; compute `block_address = address >> 6`; precompute `l1_base`, `l2_base`, `t1`, `t2`, `l1_set`.
2. **L1 probe** — `l1.probe(block_address)`. On hit (`[[likely]]`): `++l1_hits`, touch LRU, set dirty on write, `continue`.
3. **L1 miss** — `++l1_misses`, then `l2.probe(block_address)`:
  - **L2 hit**: `++l2_hits`, touch, dirty on write.
  - **L2 miss**: `++l2_misses`, `pick_victim` on L2; if evicted line is dirty, `++dirty_writebacks`; install new line (valid=1, dirty=0, tag=t2).
4. **Fill L1** — `pick_victim` on L1. If evicted L1 line is dirty:
  - Reconstruct block address: `bv = (l1.tag[victim] << 6) | l1_set`
  - Map to L2: `s2v = bv & 511`, `t2v = bv >> 9`, `l2v_base = s2v << 3`
  - If line already in L2 (`probe_at`), mark dirty; else allocate an L2 slot (evicting dirty L2 line to memory if needed) and install with dirty=1.
5. **Install into L1** — valid=1, dirty=`is_write`, tag=t1, touch LRU.

Counter semantics: L2 stats only update on L1 misses; `dirty_writebacks` only counts dirty lines evicted from L2 to main memory.

### Design choices

- **Templated `Level<SETS, TAG_SHIFT>`** — L1 and L2 share one implementation; set masks and tag shifts are compile-time constants.
- **Global-stamp LRU** — one monotonic counter, O(8) min scan per eviction; victim is the way with the lowest stamp.
- **Precomputed addressing** — `l1_base`, `l2_base`, `t1`, `t2`, `l1_set` computed once per access before any probe.
- `**probe_at` for writeback** — L1 dirty eviction already knows the L2 set/tag, so it skips re-deriving from a full address.
- `**[[likely]]` on L1 hit** — hints the branch predictor for the dominant case.
- **Linear 8-way scan** — no SIMD yet; simple and predictable for 8 associativity.

Correctness verified against `data/tiny.stats.json` locally and on the judge (public + hidden traces).