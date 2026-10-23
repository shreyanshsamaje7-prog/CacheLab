#include "cachelab/cache.hpp"

#include <stdexcept>

namespace cachelab {

namespace {
bool is_pow2(std::uint64_t x) { return x != 0 && (x & (x - 1)) == 0; }
std::uint32_t log2_u64(std::uint64_t x) {
  std::uint32_t n = 0;
  while (x > 1) { x >>= 1; ++n; }
  return n;
}
}  // namespace

ReplacementPolicy parse_policy(const std::string& name) {
  if (name == "lru" || name == "LRU") return ReplacementPolicy::LRU;
  if (name == "fifo" || name == "FIFO") return ReplacementPolicy::FIFO;
  if (name == "random" || name == "RANDOM" || name == "Random") return ReplacementPolicy::Random;
  throw std::invalid_argument("unknown replacement policy '" + name + "' (use lru, fifo or random)");
}

std::string to_string(ReplacementPolicy policy) {
  switch (policy) {
    case ReplacementPolicy::LRU: return "LRU";
    case ReplacementPolicy::FIFO: return "FIFO";
    case ReplacementPolicy::Random: return "Random";
  }
  return "?";
}

void CacheConfig::validate() const {
  if (!is_pow2(block_bytes)) throw std::invalid_argument("block size must be a power of two");
  if (!is_pow2(size_bytes)) throw std::invalid_argument("cache size must be a power of two");
  if (size_bytes < block_bytes) throw std::invalid_argument("cache size must be >= block size");
  const std::uint64_t lines = num_lines();
  if (ways != 0) {
    if (!is_pow2(ways)) throw std::invalid_argument("ways must be 0 (fully associative) or a power of two");
    if (ways > lines) throw std::invalid_argument("ways cannot exceed the number of cache lines");
  }
}

std::string CacheConfig::mapping_name() const {
  const std::uint32_t w = effective_ways();
  if (w == 1) return "direct-mapped";
  if (w == num_lines()) return "fully associative";
  return std::to_string(w) + "-way set-associative";
}

bool LruTable::touch(std::uint64_t key) {
  auto it = index_.find(key);
  if (it != index_.end()) {
    order_.splice(order_.begin(), order_, it->second);
    return true;
  }
  order_.push_front(key);
  index_[key] = order_.begin();
  if (order_.size() > capacity_) {
    index_.erase(order_.back());
    order_.pop_back();
  }
  return false;
}

Cache::Cache(const CacheConfig& config)
    : cfg_(config),
      ways_(0),
      sets_(0),
      offset_bits_(0),
      index_bits_(0),
      shadow_(config.size_bytes / (config.block_bytes ? config.block_bytes : 1)) {
  cfg_.validate();
  ways_ = cfg_.effective_ways();
  sets_ = cfg_.num_sets();
  offset_bits_ = log2_u64(cfg_.block_bytes);
  index_bits_ = log2_u64(sets_);
  lines_.assign(sets_ * ways_, Line{});
}

void Cache::reset() {
  lines_.assign(sets_ * ways_, Line{});
  tick_ = 0;
  stats_ = CacheStats{};
  rng_.seed(0xCAC4EULL);
  seen_blocks_.clear();
  shadow_.clear();
}

std::uint32_t Cache::choose_victim(Line* set) {
  for (std::uint32_t w = 0; w < ways_; ++w)
    if (!set[w].valid) return w;  // always fill an empty way first

  switch (cfg_.policy) {
    case ReplacementPolicy::LRU: {
      std::uint32_t victim = 0;
      for (std::uint32_t w = 1; w < ways_; ++w)
        if (set[w].last_used < set[victim].last_used) victim = w;
      return victim;
    }
    case ReplacementPolicy::FIFO: {
      std::uint32_t victim = 0;
      for (std::uint32_t w = 1; w < ways_; ++w)
        if (set[w].inserted < set[victim].inserted) victim = w;
      return victim;
    }
    case ReplacementPolicy::Random:
      return static_cast<std::uint32_t>(rng_() % ways_);
  }
  return 0;
}

AccessResult Cache::access(std::uint64_t address, bool is_write) {
  const std::uint64_t block = address >> offset_bits_;
  const std::uint64_t set_index = block & (sets_ - 1);
  const std::uint64_t tag = block >> index_bits_;
  Line* set = &lines_[set_index * ways_];

  ++tick_;
  ++stats_.accesses;
  is_write ? ++stats_.writes : ++stats_.reads;

  // The shadow cache sees every access, hit or miss, so it always reflects
  // what a fully-associative LRU cache of the same capacity would hold.
  bool shadow_hit = false;
  bool first_touch = false;
  if (cfg_.classify_misses) {
    shadow_hit = shadow_.touch(block);
    first_touch = seen_blocks_.insert(block).second;
  }

  AccessResult result;
  for (std::uint32_t w = 0; w < ways_; ++w) {
    if (set[w].valid && set[w].tag == tag) {
      set[w].last_used = tick_;
      set[w].dirty = set[w].dirty || is_write;
      ++stats_.hits;
      result.hit = true;
      return result;
    }
  }

  // ---- miss ----
  ++stats_.misses;
  is_write ? ++stats_.write_misses : ++stats_.read_misses;
  if (cfg_.classify_misses) {
    if (first_touch) { result.miss_type = MissType::Compulsory; ++stats_.compulsory; }
    else if (!shadow_hit) { result.miss_type = MissType::Capacity; ++stats_.capacity; }
    else { result.miss_type = MissType::Conflict; ++stats_.conflict; }
  }

  const std::uint32_t v = choose_victim(set);
  if (set[v].valid) {
    result.evicted = true;
    ++stats_.evictions;
    if (set[v].dirty) { result.writeback = true; ++stats_.writebacks; }
  }
  set[v].valid = true;
  set[v].tag = tag;
  set[v].dirty = is_write;  // write-allocate: a write miss fills the line and dirties it
  set[v].last_used = tick_;
  set[v].inserted = tick_;
  return result;
}

}  // namespace cachelab
