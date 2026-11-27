// Dependency-free unit tests for the CacheLab simulator.
// Expected values in the "scenario" tests are worked out by hand in the comments.
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "cachelab/cache.hpp"
#include "cachelab/trace.hpp"

using namespace cachelab;

static int g_failures = 0, g_checks = 0;

#define CHECK(cond)                                                                   \
  do {                                                                                \
    ++g_checks;                                                                       \
    if (!(cond)) { ++g_failures; std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond "\n"; } \
  } while (0)

#define CHECK_EQ(a, b)                                                                \
  do {                                                                                \
    ++g_checks;                                                                       \
    const auto va_ = (a); const auto vb_ = (b);                                       \
    if (!(va_ == vb_)) { ++g_failures; std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK_EQ failed: " #a " (" << va_ << ") != " #b " (" << vb_ << ")\n"; } \
  } while (0)

#define CHECK_THROWS(expr)                                                            \
  do {                                                                                \
    ++g_checks;                                                                       \
    bool threw_ = false;                                                              \
    try { expr; } catch (const std::exception&) { threw_ = true; }                    \
    if (!threw_) { ++g_failures; std::cerr << __FILE__ << ":" << __LINE__ << ": expected exception: " #expr "\n"; } \
  } while (0)

static CacheConfig cfg(std::uint64_t size, std::uint32_t block, std::uint32_t ways,
                       ReplacementPolicy p = ReplacementPolicy::LRU) {
  CacheConfig c;
  c.size_bytes = size; c.block_bytes = block; c.ways = ways; c.policy = p;
  return c;
}

static CacheStats run(const CacheConfig& c, const std::vector<std::uint64_t>& addrs) {
  Cache cache(c);
  for (auto a : addrs) cache.access(a, false);
  return cache.stats();
}

// --- basic locality -----------------------------------------------------------

static void test_spatial_locality() {
  // 64 B lines: eight 8-byte reads inside one line -> 1 miss, 7 hits.
  auto s = run(cfg(4096, 64, 1), {0, 8, 16, 24, 32, 40, 48, 56});
  CHECK_EQ(s.accesses, 8u); CHECK_EQ(s.misses, 1u); CHECK_EQ(s.hits, 7u);
  // Crossing into the next line costs one more miss.
  s = run(cfg(4096, 64, 1), {0, 56, 64});
  CHECK_EQ(s.misses, 2u); CHECK_EQ(s.hits, 1u);
}

static void test_temporal_locality() {
  auto s = run(cfg(4096, 64, 1), {0x1000, 0x1000, 0x1000});
  CHECK_EQ(s.misses, 1u); CHECK_EQ(s.hits, 2u);
}

// --- mapping ------------------------------------------------------------------

static void test_direct_mapped_conflict() {
  // 256 B / 64 B = 4 lines, direct-mapped => 4 sets. Blocks 0 and 4 both map to set 0.
  // A,B,A,B thrashes: 4 misses = 2 compulsory + 2 conflict (a fully-associative cache would hit).
  auto s = run(cfg(256, 64, 1), {0, 256, 0, 256});
  CHECK_EQ(s.misses, 4u); CHECK_EQ(s.hits, 0u);
  CHECK_EQ(s.compulsory, 2u); CHECK_EQ(s.conflict, 2u); CHECK_EQ(s.capacity, 0u);
}

static void test_two_way_removes_conflict() {
  // Same trace, 2-way: 2 sets; blocks 0 and 4 share set 0 but both fit -> 2 misses, 2 hits.
  auto s = run(cfg(256, 64, 2), {0, 256, 0, 256});
  CHECK_EQ(s.misses, 2u); CHECK_EQ(s.hits, 2u); CHECK_EQ(s.conflict, 0u);
}

static void test_fully_associative_geometry() {
  CacheConfig c = cfg(256, 64, 0);
  c.validate();
  CHECK_EQ(c.num_sets(), 1u); CHECK_EQ(c.effective_ways(), 4u);
  CHECK(c.mapping_name() == "fully associative");
  CHECK(cfg(256, 64, 1).mapping_name() == "direct-mapped");
  CHECK(cfg(256, 64, 2).mapping_name() == "2-way set-associative");
  // Explicitly asking for ways == lines is the same as fully associative.
  CHECK(cfg(256, 64, 4).mapping_name() == "fully associative");
}

// --- replacement policies ------------------------------------------------------

static void test_lru_order() {
  // One set, 2 ways. Blocks A=0, B=64, C=128.  Sequence: A B A C B A
  //   A miss, B miss, A hit, C miss (evict LRU=B), B miss (evict LRU=A), A miss (evict LRU=C)
  //   => 5 misses, 1 hit.
  const std::vector<std::uint64_t> seq = {0, 64, 0, 128, 64, 0};
  auto s = run(cfg(128, 64, 2, ReplacementPolicy::LRU), seq);
  CHECK_EQ(s.misses, 5u); CHECK_EQ(s.hits, 1u);
}

static void test_fifo_differs_from_lru() {
  // Same sequence under FIFO:
  //   A miss, B miss, A hit, C miss (evict oldest=A), B hit, A miss (evict oldest=B)
  //   => 4 misses, 2 hits.
  const std::vector<std::uint64_t> seq = {0, 64, 0, 128, 64, 0};
  auto s = run(cfg(128, 64, 2, ReplacementPolicy::FIFO), seq);
  CHECK_EQ(s.misses, 4u); CHECK_EQ(s.hits, 2u);
}

static void test_random_is_reproducible() {
  std::vector<std::uint64_t> seq;
  for (int r = 0; r < 50; ++r) for (std::uint64_t b = 0; b < 12; ++b) seq.push_back(b * 64);
  auto s1 = run(cfg(512, 64, 4, ReplacementPolicy::Random), seq);
  auto s2 = run(cfg(512, 64, 4, ReplacementPolicy::Random), seq);
  CHECK_EQ(s1.hits, s2.hits); CHECK_EQ(s1.misses, s2.misses);
}

// --- capacity / 3C ---------------------------------------------------------------

static void test_lru_cyclic_capacity() {
  // Fully associative, 4 lines. Cycling 4 blocks x3 -> 4 misses, 8 hits.
  std::vector<std::uint64_t> four, five;
  for (int r = 0; r < 3; ++r) for (std::uint64_t b = 0; b < 4; ++b) four.push_back(b * 64);
  auto s = run(cfg(256, 64, 0), four);
  CHECK_EQ(s.misses, 4u); CHECK_EQ(s.hits, 8u);
  // Cycling 5 blocks under LRU never hits (classic LRU thrash): 15 misses = 5 compulsory + 10 capacity.
  for (int r = 0; r < 3; ++r) for (std::uint64_t b = 0; b < 5; ++b) five.push_back(b * 64);
  s = run(cfg(256, 64, 0), five);
  CHECK_EQ(s.misses, 15u); CHECK_EQ(s.hits, 0u);
  CHECK_EQ(s.compulsory, 5u); CHECK_EQ(s.capacity, 10u); CHECK_EQ(s.conflict, 0u);
}

// --- write policy ------------------------------------------------------------------

static void test_write_back() {
  // Direct-mapped, 2 lines (blocks 0 and 2 share set 0).
  Cache c(cfg(128, 64, 1));
  auto r1 = c.access(0, true);     // write miss, line becomes dirty
  CHECK(!r1.hit); CHECK(!r1.evicted);
  auto r2 = c.access(128, false);  // evicts the dirty line -> write-back
  CHECK(!r2.hit); CHECK(r2.evicted); CHECK(r2.writeback);
  auto r3 = c.access(0, false);    // evicts a clean line -> no write-back
  CHECK(r3.evicted); CHECK(!r3.writeback);
  CHECK_EQ(c.stats().evictions, 2u); CHECK_EQ(c.stats().writebacks, 1u);
  // Write hit marks the line dirty.
  Cache d(cfg(128, 64, 1));
  d.access(64, false);
  CHECK(d.access(64, true).hit);
  d.access(192, false);  // block 3 -> set 1, evicts dirty block 1
  CHECK_EQ(d.stats().writebacks, 1u);
}

// --- configuration & parsing -----------------------------------------------------------

static void test_config_validation() {
  CHECK_THROWS(Cache(cfg(1000, 64, 1)));   // size not power of two
  CHECK_THROWS(Cache(cfg(1024, 48, 1)));   // block not power of two
  CHECK_THROWS(Cache(cfg(1024, 64, 3)));   // ways not power of two
  CHECK_THROWS(Cache(cfg(128, 64, 4)));    // more ways than lines
  CHECK_THROWS(Cache(cfg(32, 64, 1)));     // smaller than a block
  CHECK_THROWS(parse_policy("mru"));
  CHECK(parse_policy("lru") == ReplacementPolicy::LRU);
}

static void test_trace_parsing() {
  MemAccess a;
  CHECK(parse_trace_line("R 0x10", a)); CHECK_EQ(a.address, 16u); CHECK(!a.is_write);
  CHECK(parse_trace_line("W 32", a));   CHECK_EQ(a.address, 32u); CHECK(a.is_write);
  CHECK(parse_trace_line("0x20", a));   CHECK_EQ(a.address, 32u); CHECK(!a.is_write);
  CHECK(parse_trace_line("  w 0xFF   # trailing comment", a)); CHECK_EQ(a.address, 255u); CHECK(a.is_write);
  CHECK(!parse_trace_line("", a));
  CHECK(!parse_trace_line("   # just a comment", a));
  CHECK_THROWS(parse_trace_line("R", a));
  CHECK_THROWS(parse_trace_line("R 0x10 junk", a));
  CHECK_THROWS(parse_trace_line("R zzz", a));
  CHECK_THROWS(parse_trace_line("R 12abc", a));
}

// --- generated workloads --------------------------------------------------------------

static void test_matmul_trace_counts() {
  const char* orders[] = {"ijk", "ikj", "jik", "jki", "kij", "kji", "blocked"};
  for (std::uint32_t n : {1u, 4u, 5u, 9u}) {
    std::uint64_t ref_sum = 0, ref_count = 0;
    bool first = true;
    for (const char* o : orders) {
      MatmulTraceParams p; p.n = n; p.order = parse_loop_order(o); p.tile = 2;  // 2 does not divide 5 or 9
      std::uint64_t sum = 0, count = 0, writes = 0;
      generate_matmul_trace(p, [&](std::uint64_t addr, bool w) { sum += addr; ++count; writes += w; });
      CHECK_EQ(count, 4ull * n * n * n);
      CHECK_EQ(writes, 1ull * n * n * n);
      if (first) { ref_sum = sum; ref_count = count; first = false; }
      CHECK_EQ(sum, ref_sum);        // every order touches exactly the same multiset of addresses
      CHECK_EQ(count, ref_count);
    }
  }
}

static void test_invariants_on_workloads() {
  for (std::uint32_t ways : {1u, 2u, 4u, 0u}) {
    for (const char* o : {"ijk", "ikj", "jki", "blocked"}) {
      MatmulTraceParams p; p.n = 16; p.order = parse_loop_order(o); p.tile = 4;
      Cache c(cfg(2048, 64, ways));
      generate_matmul_trace(p, [&](std::uint64_t a, bool w) { c.access(a, w); });
      const auto& s = c.stats();
      CHECK_EQ(s.hits + s.misses, s.accesses);
      CHECK_EQ(s.reads + s.writes, s.accesses);
      CHECK_EQ(s.compulsory + s.capacity + s.conflict, s.misses);
      CHECK_EQ(s.read_misses + s.write_misses, s.misses);
      CHECK_EQ(s.accesses, 4ull * 16 * 16 * 16);
      if (ways == 0) CHECK_EQ(s.conflict, 0u);  // a fully-associative LRU cache has no conflict misses by definition
    }
  }
}

static void test_locality_ranking() {
  // Row-major C += A*B: ikj has unit-stride inner loops, jki has stride-n on A and C.
  auto rate = [](const char* order) {
    MatmulTraceParams p; p.n = 32; p.order = parse_loop_order(order); p.tile = 8;
    Cache c(cfg(4096, 64, 4));
    generate_matmul_trace(p, [&](std::uint64_t a, bool w) { c.access(a, w); });
    return c.stats().hit_rate();
  };
  CHECK(rate("ikj") > rate("ijk"));
  CHECK(rate("ijk") > rate("jki"));
  CHECK(rate("blocked") > rate("ijk"));
}

static void test_reset() {
  Cache c(cfg(256, 64, 1));
  for (std::uint64_t a : {0, 256, 0}) c.access(a, false);
  const auto before = c.stats().misses;
  c.reset();
  CHECK_EQ(c.stats().accesses, 0u);
  for (std::uint64_t a : {0, 256, 0}) c.access(a, false);
  CHECK_EQ(c.stats().misses, before);
}

// --- Two-level Hierarchy & AMAT tests -----------------------------------------

static void test_hierarchy_hit_miss_and_memory() {
  HierarchyConfig hc;
  hc.l1 = cfg(256, 64, 1);   // 4 lines direct-mapped
  hc.l2 = cfg(1024, 64, 4);  // 16 lines 4-way associative
  hc.latencies = {4.0, 14.0, 150.0};
  CacheHierarchy h(hc);

  // 1. Initial access to 0x0: misses L1 and L2, fetches from memory.
  auto r1 = h.access(0x0, false);
  CHECK(!r1.l1_hit);
  CHECK(!r1.l2_hit);
  CHECK(r1.memory_access);
  CHECK_EQ(h.stats().memory_reads, 1u);

  // 2. Immediate re-access to 0x0: hits in L1!
  auto r2 = h.access(0x0, false);
  CHECK(r2.l1_hit);
  CHECK(!r2.l2_hit);
  CHECK(!r2.memory_access);
  CHECK_EQ(h.stats().l1.hits, 1u);
  CHECK_EQ(h.stats().l2.accesses, 1u);

  // 3. Evict 0x0 from L1 by accessing address that maps to set 0 in L1: 256 (0x100).
  auto r3 = h.access(256, false);
  CHECK(!r3.l1_hit);
  CHECK(!r3.l2_hit);
  CHECK(r3.memory_access);

  // 4. Access 0x0 again: L1 misses (was evicted by 256), but L2 hits (L2 holds both)!
  auto r4 = h.access(0x0, false);
  CHECK(!r4.l1_hit);
  CHECK(r4.l2_hit);
  CHECK(!r4.memory_access);
  CHECK_EQ(h.stats().l2.hits, 1u);
}

static void test_hierarchy_dirty_writebacks() {
  HierarchyConfig hc;
  hc.l1 = cfg(256, 64, 1);   // 4 sets, 1 line per set
  hc.l2 = cfg(512, 64, 1);   // 8 sets, 1 line per set (direct mapped)
  hc.latencies = {4.0, 14.0, 150.0};
  CacheHierarchy h(hc);

  // Write to 0x0. Misses L1 and L2, fills into L1 and becomes dirty in L1.
  h.access(0x0, true);
  CHECK_EQ(h.stats().l1.writebacks, 0u);
  CHECK_EQ(h.stats().l2.writes, 0u);

  // Access 256 (set 0 in L1). Evicts 0x0 from L1 as dirty!
  // L1 writes back 0x0 to L2.
  auto r = h.access(256, false);
  CHECK(r.l1_writeback_to_l2);
  CHECK_EQ(h.stats().l1.writebacks, 1u);
  CHECK_EQ(h.stats().l2.writes, 1u);
  CHECK_EQ(h.stats().memory_writes, 0u);

  // Now in L2, 0x0 maps to set 0 (block 0 % 8 = 0).
  // Address 512 also maps to set 0 in L2 (block 8 % 8 = 0).
  // When 512 is accessed and misses L2, L2 evicts 0x0!
  // Because 0x0 was dirty in L2, L2 writes it back to main memory.
  auto r_evict_l2 = h.access(512, false);
  CHECK(r_evict_l2.l2_writeback_to_mem);
  CHECK_EQ(h.stats().l2.writebacks, 1u);
  CHECK_EQ(h.stats().memory_writes, 1u);
}

static void test_hierarchy_amat_calculation() {
  // 1. Direct hand-computed verification of the formula:
  // L1: 100 accesses, 90 hits, 10 misses -> L1 miss rate = 0.10
  // L2: receives 10 accesses, 8 hits, 2 misses -> L2 miss rate = 0.20
  // latencies: L1 hit = 4.0, L2 hit = 14.0, mem = 150.0
  // AMAT = 4.0 + 0.10 * (14.0 + 0.20 * 150.0) = 4.0 + 0.10 * 44.0 = 8.4 cycles.
  HierarchyLatencies lat{4.0, 14.0, 150.0};
  HierarchyStats hs;
  hs.l1.accesses = 100; hs.l1.hits = 90; hs.l1.misses = 10;
  hs.l2.accesses = 10; hs.l2.hits = 8; hs.l2.misses = 2;
  CHECK(std::abs(hs.amat(lat) - 8.4) < 1e-9);

  // 2. End-to-end simulation verification:
  HierarchyConfig hc;
  hc.l1 = cfg(1024, 64, 2);
  hc.l2 = cfg(4096, 64, 4);
  hc.latencies = lat;
  CacheHierarchy h(hc);

  // 10 distinct lines: 1st access misses both L1 and L2 (10 L1 misses, 10 L2 misses)
  for (std::uint64_t i = 0; i < 10; ++i) {
    h.access(i * 64, false);
  }
  // Now 90 accesses hitting in L1 (9 accesses to each of the 10 lines):
  for (int rep = 0; rep < 9; ++rep) {
    for (std::uint64_t i = 0; i < 10; ++i) {
      h.access(i * 64, false);
    }
  }

  const auto& s = h.stats();
  CHECK_EQ(s.l1.accesses, 100u);
  CHECK_EQ(s.l1.hits, 90u);
  CHECK_EQ(s.l1.misses, 10u);
  CHECK_EQ(s.l2.accesses, 10u);
  CHECK_EQ(s.l2.hits, 0u);
  CHECK_EQ(s.l2.misses, 10u);
  // L1 miss rate = 0.10, L2 miss rate = 1.0
  // AMAT = 4.0 + 0.10 * (14.0 + 1.0 * 150.0) = 4.0 + 0.10 * 164.0 = 20.4 cycles.
  CHECK(std::abs(h.amat() - 20.4) < 1e-9);
}

static void test_hierarchy_invariants_and_workloads() {
  HierarchyConfig hc;
  hc.l1 = cfg(1024, 64, 2);
  hc.l2 = cfg(4096, 64, 4);
  hc.latencies = {4.0, 12.0, 120.0};
  CacheHierarchy h(hc);

  MatmulTraceParams p; p.n = 16; p.order = LoopOrder::IKJ; p.tile = 4;
  generate_matmul_trace(p, [&](std::uint64_t a, bool w) { h.access(a, w); });

  const auto& s = h.stats();
  CHECK_EQ(s.l1.accesses, s.l1.hits + s.l1.misses);
  CHECK_EQ(s.l2.accesses, s.l2.hits + s.l2.misses);
  CHECK_EQ(s.l2.accesses, s.l1.misses + s.l1.writebacks);
  CHECK_EQ(s.memory_reads, s.l2.read_misses);
  CHECK_EQ(s.memory_writes, s.l2.writebacks);
  CHECK(h.amat() >= hc.latencies.l1_hit_cycles);
}

static void test_hierarchy_validation() {
  HierarchyConfig hc;
  hc.l1 = cfg(2048, 64, 2);
  hc.l2 = cfg(1024, 64, 2); // Error: L2 < L1
  hc.latencies = {4.0, 14.0, 150.0};
  CHECK_THROWS(hc.validate());

  hc.l2 = cfg(4096, 64, 2);
  hc.latencies.l1_hit_cycles = -1.0; // Error: negative latency
  CHECK_THROWS(hc.validate());
}

int main() {
  test_spatial_locality();
  test_temporal_locality();
  test_direct_mapped_conflict();
  test_two_way_removes_conflict();
  test_fully_associative_geometry();
  test_lru_order();
  test_fifo_differs_from_lru();
  test_random_is_reproducible();
  test_lru_cyclic_capacity();
  test_write_back();
  test_config_validation();
  test_trace_parsing();
  test_matmul_trace_counts();
  test_invariants_on_workloads();
  test_locality_ranking();
  test_reset();

  test_hierarchy_hit_miss_and_memory();
  test_hierarchy_dirty_writebacks();
  test_hierarchy_amat_calculation();
  test_hierarchy_invariants_and_workloads();
  test_hierarchy_validation();

  if (g_failures) { std::cerr << g_failures << " of " << g_checks << " checks FAILED\n"; return 1; }
  std::cout << "All " << g_checks << " checks passed\n";
  return 0;
}
