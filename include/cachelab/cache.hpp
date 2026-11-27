// CacheLab - configurable CPU cache simulator.
//
// Models a single-level, write-back / write-allocate data cache with
// direct-mapped, N-way set-associative or fully associative mapping and
// LRU / FIFO / Random replacement. Misses are optionally classified with
// the "3C" model (compulsory, capacity, conflict).
#pragma once

#include <cstdint>
#include <list>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cachelab {

enum class ReplacementPolicy { LRU, FIFO, Random };

ReplacementPolicy parse_policy(const std::string& name);  // throws std::invalid_argument
std::string to_string(ReplacementPolicy policy);

struct CacheConfig {
  std::uint64_t size_bytes = 32 * 1024;  // total capacity
  std::uint32_t block_bytes = 64;        // cache line size
  std::uint32_t ways = 8;                // 1 = direct-mapped, 0 = fully associative
  ReplacementPolicy policy = ReplacementPolicy::LRU;
  bool classify_misses = true;           // enable 3C classification (extra memory/time)

  std::uint64_t num_lines() const { return size_bytes / block_bytes; }
  std::uint32_t effective_ways() const { return ways == 0 ? static_cast<std::uint32_t>(num_lines()) : ways; }
  std::uint64_t num_sets() const { return num_lines() / effective_ways(); }

  // Throws std::invalid_argument if the geometry is not a valid power-of-two cache.
  void validate() const;
  // "direct-mapped", "4-way set-associative" or "fully associative".
  std::string mapping_name() const;
};

enum class MissType { None, Compulsory, Capacity, Conflict };

struct AccessResult {
  bool hit = false;
  MissType miss_type = MissType::None;
  bool evicted = false;     // a valid line was replaced
  bool writeback = false;   // the replaced line was dirty
  std::uint64_t evicted_address = 0;  // byte address of evicted line
};

struct CacheStats {
  std::uint64_t accesses = 0, reads = 0, writes = 0;
  std::uint64_t hits = 0, misses = 0;
  std::uint64_t read_misses = 0, write_misses = 0;
  std::uint64_t compulsory = 0, capacity = 0, conflict = 0;
  std::uint64_t evictions = 0, writebacks = 0;

  double hit_rate() const { return accesses ? static_cast<double>(hits) / accesses : 0.0; }
  double miss_rate() const { return accesses ? static_cast<double>(misses) / accesses : 0.0; }
};

// O(1) fully-associative LRU table used as the "shadow cache" for 3C classification.
class LruTable {
 public:
  explicit LruTable(std::uint64_t capacity) : capacity_(capacity) {}
  // Returns true on hit. Always leaves `key` as most-recently-used.
  bool touch(std::uint64_t key);
  void clear() { order_.clear(); index_.clear(); }

 private:
  std::uint64_t capacity_;
  std::list<std::uint64_t> order_;  // front = MRU
  std::unordered_map<std::uint64_t, std::list<std::uint64_t>::iterator> index_;
};

class Cache {
 public:
  explicit Cache(const CacheConfig& config);

  AccessResult access(std::uint64_t address, bool is_write);
  void reset();

  const CacheStats& stats() const { return stats_; }
  const CacheConfig& config() const { return cfg_; }

 private:
  struct Line {
    bool valid = false;
    bool dirty = false;
    std::uint64_t tag = 0;
    std::uint64_t last_used = 0;  // for LRU
    std::uint64_t inserted = 0;   // for FIFO
  };

  std::uint32_t choose_victim(Line* set);

  CacheConfig cfg_;
  std::uint32_t ways_;
  std::uint64_t sets_;
  std::uint32_t offset_bits_, index_bits_;
  std::vector<Line> lines_;  // sets_ * ways_, set-major
  std::uint64_t tick_ = 0;
  CacheStats stats_;
  std::mt19937_64 rng_{0xCAC4EULL};  // fixed seed => reproducible Random policy

  std::unordered_set<std::uint64_t> seen_blocks_;  // for compulsory misses
  LruTable shadow_;                                // fully-associative LRU, same capacity
};

// Illustrative access latencies (in processor cycles) for AMAT modeling.
struct HierarchyLatencies {
  double l1_hit_cycles = 4.0;
  double l2_hit_cycles = 14.0;
  double mem_penalty_cycles = 150.0;
};

// Configuration for a two-level cache hierarchy (L1 + L2).
// Inclusion policy: Non-inclusive / Non-exclusive (NINE) with write-back + write-allocate.
struct HierarchyConfig {
  CacheConfig l1;
  CacheConfig l2;
  HierarchyLatencies latencies;

  void validate() const;
};

struct HierarchyAccessResult {
  bool l1_hit = false;
  bool l2_hit = false;
  bool memory_access = false;
  bool l1_writeback_to_l2 = false;
  bool l2_writeback_to_mem = false;
};

struct HierarchyStats {
  CacheStats l1;
  CacheStats l2;
  std::uint64_t memory_reads = 0;
  std::uint64_t memory_writes = 0;

  std::uint64_t memory_accesses() const { return memory_reads + memory_writes; }

  // AMAT = L1_hit + L1_miss_rate * (L2_hit + L2_local_miss_rate * mem_penalty)
  double amat(const HierarchyLatencies& lat) const {
    const double l1_mr = l1.miss_rate();
    const double l2_mr = l2.miss_rate();
    return lat.l1_hit_cycles + l1_mr * (lat.l2_hit_cycles + l2_mr * lat.mem_penalty_cycles);
  }
};

class CacheHierarchy {
 public:
  explicit CacheHierarchy(const HierarchyConfig& config);

  HierarchyAccessResult access(std::uint64_t address, bool is_write);
  void reset();

  const Cache& l1() const { return l1_; }
  const Cache& l2() const { return l2_; }
  const HierarchyStats& stats() const { return stats_; }
  const HierarchyConfig& config() const { return cfg_; }
  double amat() const { return stats_.amat(cfg_.latencies); }

 private:
  HierarchyConfig cfg_;
  Cache l1_;
  Cache l2_;
  HierarchyStats stats_;
};

}  // namespace cachelab
