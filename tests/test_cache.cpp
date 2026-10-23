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

  if (g_failures) { std::cerr << g_failures << " of " << g_checks << " checks FAILED\n"; return 1; }
  std::cout << "All " << g_checks << " checks passed\n";
  return 0;
}
