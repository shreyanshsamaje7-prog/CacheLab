// cachesim - command-line front end for the CacheLab cache simulator.
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

#include "cachelab/cache.hpp"
#include "cachelab/trace.hpp"

using namespace cachelab;

namespace {

void usage(std::ostream& os) {
  os << "Usage: cachesim [cache options] (--trace FILE | --gen matmul [workload options]) [output options]\n\n"
        "L1 Cache options:\n"
        "  --size BYTES      total capacity, power of two             (default 32768)\n"
        "  --block BYTES     line size, power of two                  (default 64)\n"
        "  --ways N          1 = direct-mapped, 0 = fully associative (default 8)\n"
        "  --policy P        lru | fifo | random                      (default lru)\n"
        "  --no-classify     skip 3C miss classification (faster)\n\n"
        "L2 Cache / Hierarchy options (optional):\n"
        "  --l2-size BYTES   L2 capacity (enables 2-level hierarchy)  (default 0/disabled)\n"
        "  --l2-block BYTES  L2 line size                             (default same as L1)\n"
        "  --l2-ways N       L2 ways (1 = direct, 0 = fully assoc)   (default 8)\n"
        "  --l2-policy P     L2 replacement policy                    (default lru)\n"
        "  --l1-hit CYCLES   L1 hit latency in cycles                 (default 4.0)\n"
        "  --l2-hit CYCLES   L2 hit latency in cycles                 (default 14.0)\n"
        "  --mem-penalty C   main memory penalty in cycles            (default 150.0)\n\n"
        "Workload options:\n"
        "  --trace FILE      read an address trace (lines like 'R 0x1000' / 'W 0x1008')\n"
        "  --gen matmul      simulate the memory accesses of n x n matrix multiplication\n"
        "  --n N             matrix dimension                         (default 64)\n"
        "  --order O         ijk|ikj|jik|jki|kij|kji|blocked          (default ijk)\n"
        "  --tile T          tile edge for --order blocked            (default 16)\n\n"
        "Output options:\n"
        "  --format F        text | csv | json                        (default text)\n"
        "  --no-header       omit the CSV header row\n"
        "  --help            show this message\n";
}

std::uint64_t parse_u64(const std::string& flag, const std::string& v) {
  try {
    std::size_t used = 0;
    const auto x = std::stoull(v, &used, 0);
    if (used != v.size()) throw std::invalid_argument("x");
    return x;
  } catch (const std::exception&) {
    throw std::invalid_argument("invalid value '" + v + "' for " + flag);
  }
}

double parse_double(const std::string& flag, const std::string& v) {
  try {
    std::size_t used = 0;
    const auto x = std::stod(v, &used);
    if (used != v.size()) throw std::invalid_argument("x");
    return x;
  } catch (const std::exception&) {
    throw std::invalid_argument("invalid value '" + v + "' for " + flag);
  }
}

struct Options {
  CacheConfig cache;
  CacheConfig l2;
  HierarchyLatencies latencies;
  bool has_l2 = false;
  std::string trace_path;
  bool gen_matmul = false;
  MatmulTraceParams matmul;
  std::string format = "text";
  bool header = true;
};

Options parse_args(int argc, char** argv) {
  Options o;
  o.l2.size_bytes = 0;
  o.l2.ways = 8;
  o.l2.policy = ReplacementPolicy::LRU;
  bool explicit_l2_block = false;

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) throw std::invalid_argument("missing value for " + a);
      return argv[++i];
    };
    if (a == "--help" || a == "-h") { usage(std::cout); std::exit(0); }
    else if (a == "--size") o.cache.size_bytes = parse_u64(a, next());
    else if (a == "--block") o.cache.block_bytes = static_cast<std::uint32_t>(parse_u64(a, next()));
    else if (a == "--ways") o.cache.ways = static_cast<std::uint32_t>(parse_u64(a, next()));
    else if (a == "--policy") o.cache.policy = parse_policy(next());
    else if (a == "--no-classify") o.cache.classify_misses = false;
    else if (a == "--l2-size") { o.l2.size_bytes = parse_u64(a, next()); o.has_l2 = true; }
    else if (a == "--l2-block") { o.l2.block_bytes = static_cast<std::uint32_t>(parse_u64(a, next())); explicit_l2_block = true; }
    else if (a == "--l2-ways") o.l2.ways = static_cast<std::uint32_t>(parse_u64(a, next()));
    else if (a == "--l2-policy") o.l2.policy = parse_policy(next());
    else if (a == "--l1-hit") o.latencies.l1_hit_cycles = parse_double(a, next());
    else if (a == "--l2-hit") o.latencies.l2_hit_cycles = parse_double(a, next());
    else if (a == "--mem-penalty" || a == "--mem-lat") o.latencies.mem_penalty_cycles = parse_double(a, next());
    else if (a == "--trace") o.trace_path = next();
    else if (a == "--gen") { const std::string w = next(); if (w != "matmul") throw std::invalid_argument("unknown generator '" + w + "' (only 'matmul')"); o.gen_matmul = true; }
    else if (a == "--n") o.matmul.n = static_cast<std::uint32_t>(parse_u64(a, next()));
    else if (a == "--order") o.matmul.order = parse_loop_order(next());
    else if (a == "--tile") o.matmul.tile = static_cast<std::uint32_t>(parse_u64(a, next()));
    else if (a == "--format") o.format = next();
    else if (a == "--no-header") o.header = false;
    else throw std::invalid_argument("unknown option '" + a + "' (try --help)");
  }
  if (!explicit_l2_block) {
    o.l2.block_bytes = o.cache.block_bytes;
  }
  if (o.trace_path.empty() == !o.gen_matmul) {
    if (o.trace_path.empty()) throw std::invalid_argument("choose a workload: --trace FILE or --gen matmul");
    throw std::invalid_argument("--trace and --gen are mutually exclusive");
  }
  if (o.format != "text" && o.format != "csv" && o.format != "json") throw std::invalid_argument("--format must be text, csv or json");
  return o;
}

std::string workload_label(const Options& o) { return o.gen_matmul ? "matmul" : "trace"; }

void print_text(const Options& o, const Cache& c) {
  const auto& cfg = c.config();
  const auto& s = c.stats();
  std::cout << "CacheLab simulation\n"
            << "  cache     : " << cfg.size_bytes << " B, " << cfg.block_bytes << " B lines, " << cfg.num_lines()
            << " lines, " << cfg.num_sets() << " sets\n"
            << "  mapping   : " << cfg.mapping_name() << " (" << cfg.effective_ways() << " ways), policy " << to_string(cfg.policy) << "\n";
  if (o.gen_matmul) {
    std::cout << "  workload  : matmul n=" << o.matmul.n << " order=" << to_string(o.matmul.order);
    if (o.matmul.order == LoopOrder::Blocked) std::cout << " tile=" << o.matmul.tile;
    std::cout << "\n";
  } else {
    std::cout << "  workload  : trace " << o.trace_path << "\n";
  }
  std::cout << "\n  accesses  : " << s.accesses << " (" << s.reads << " reads, " << s.writes << " writes)\n"
            << "  hits      : " << s.hits << "\n"
            << "  misses    : " << s.misses << " (" << s.read_misses << " read, " << s.write_misses << " write)\n"
            << std::fixed << std::setprecision(4)
            << "  hit rate  : " << s.hit_rate() * 100.0 << " %\n"
            << "  miss rate : " << s.miss_rate() * 100.0 << " %\n";
  if (cfg.classify_misses) {
    std::cout << "  miss types: compulsory " << s.compulsory << ", capacity " << s.capacity << ", conflict " << s.conflict << "\n";
  }
  std::cout << "  evictions : " << s.evictions << " (" << s.writebacks << " dirty write-backs)\n";
}

void print_csv(const Options& o, const Cache& c) {
  const auto& cfg = c.config();
  const auto& s = c.stats();
  if (o.header) {
    std::cout << "size_bytes,block_bytes,ways,mapping,policy,workload,n,order,tile,accesses,reads,writes,hits,misses,"
                 "hit_rate,compulsory,capacity,conflict,evictions,writebacks\n";
  }
  std::cout << cfg.size_bytes << ',' << cfg.block_bytes << ',' << cfg.effective_ways() << ',' << cfg.mapping_name() << ','
            << to_string(cfg.policy) << ',' << workload_label(o) << ','
            << (o.gen_matmul ? std::to_string(o.matmul.n) : "") << ',' << (o.gen_matmul ? to_string(o.matmul.order) : "") << ','
            << (o.gen_matmul && o.matmul.order == LoopOrder::Blocked ? std::to_string(o.matmul.tile) : "") << ','
            << s.accesses << ',' << s.reads << ',' << s.writes << ',' << s.hits << ',' << s.misses << ','
            << std::setprecision(8) << s.hit_rate() << ',' << s.compulsory << ',' << s.capacity << ',' << s.conflict << ','
            << s.evictions << ',' << s.writebacks << '\n';
}

void print_json(const Options& o, const Cache& c) {
  const auto& cfg = c.config();
  const auto& s = c.stats();
  std::cout << std::setprecision(8) << "{\n"
            << "  \"cache\": {\"size_bytes\": " << cfg.size_bytes << ", \"block_bytes\": " << cfg.block_bytes
            << ", \"ways\": " << cfg.effective_ways() << ", \"sets\": " << cfg.num_sets() << ", \"mapping\": \"" << cfg.mapping_name()
            << "\", \"policy\": \"" << to_string(cfg.policy) << "\"},\n"
            << "  \"workload\": {\"kind\": \"" << workload_label(o) << "\"";
  if (o.gen_matmul) std::cout << ", \"n\": " << o.matmul.n << ", \"order\": \"" << to_string(o.matmul.order) << "\", \"tile\": " << o.matmul.tile;
  std::cout << "},\n"
            << "  \"stats\": {\"accesses\": " << s.accesses << ", \"reads\": " << s.reads << ", \"writes\": " << s.writes
            << ", \"hits\": " << s.hits << ", \"misses\": " << s.misses << ", \"hit_rate\": " << s.hit_rate()
            << ", \"compulsory\": " << s.compulsory << ", \"capacity\": " << s.capacity << ", \"conflict\": " << s.conflict
            << ", \"evictions\": " << s.evictions << ", \"writebacks\": " << s.writebacks << "}\n}\n";
}

void print_hierarchy_text(const Options& o, const CacheHierarchy& h) {
  const auto& l1_cfg = h.l1().config();
  const auto& l2_cfg = h.l2().config();
  const auto& s = h.stats();
  const auto& lat = h.config().latencies;

  std::cout << "CacheLab two-level hierarchy simulation\n"
            << "  L1 cache  : " << l1_cfg.size_bytes << " B, " << l1_cfg.block_bytes << " B lines, "
            << l1_cfg.num_lines() << " lines, " << l1_cfg.num_sets() << " sets\n"
            << "              mapping: " << l1_cfg.mapping_name() << ", policy " << to_string(l1_cfg.policy) << "\n"
            << "  L2 cache  : " << l2_cfg.size_bytes << " B, " << l2_cfg.block_bytes << " B lines, "
            << l2_cfg.num_lines() << " lines, " << l2_cfg.num_sets() << " sets\n"
            << "              mapping: " << l2_cfg.mapping_name() << ", policy " << to_string(l2_cfg.policy) << "\n"
            << "  hierarchy : Non-inclusive / Non-exclusive (NINE), write-back + write-allocate\n"
            << "  latencies : L1 hit " << lat.l1_hit_cycles << " cyc, L2 hit " << lat.l2_hit_cycles
            << " cyc, memory penalty " << lat.mem_penalty_cycles << " cyc\n";

  if (o.gen_matmul) {
    std::cout << "  workload  : matmul n=" << o.matmul.n << " order=" << to_string(o.matmul.order);
    if (o.matmul.order == LoopOrder::Blocked) std::cout << " tile=" << o.matmul.tile;
    std::cout << "\n";
  } else {
    std::cout << "  workload  : trace " << o.trace_path << "\n";
  }

  std::cout << "\n[L1 Data Cache]\n"
            << "  accesses  : " << s.l1.accesses << " (" << s.l1.reads << " reads, " << s.l1.writes << " writes)\n"
            << "  hits      : " << s.l1.hits << "\n"
            << "  misses    : " << s.l1.misses << " (" << s.l1.read_misses << " read, " << s.l1.write_misses << " write)\n"
            << std::fixed << std::setprecision(4)
            << "  hit rate  : " << s.l1.hit_rate() * 100.0 << " %\n"
            << "  miss rate : " << s.l1.miss_rate() * 100.0 << " %\n";
  if (l1_cfg.classify_misses) {
    std::cout << "  miss types: compulsory " << s.l1.compulsory << ", capacity " << s.l1.capacity << ", conflict " << s.l1.conflict << "\n";
  }
  std::cout << "  evictions : " << s.l1.evictions << " (" << s.l1.writebacks << " dirty write-backs to L2)\n";

  std::cout << "\n[L2 Unified Cache]\n"
            << "  accesses  : " << s.l2.accesses << " (" << s.l2.reads << " reads, " << s.l2.writes << " write-backs)\n"
            << "  hits      : " << s.l2.hits << "\n"
            << "  misses    : " << s.l2.misses << "\n"
            << "  local hit rate  : " << s.l2.hit_rate() * 100.0 << " %\n"
            << "  local miss rate : " << s.l2.miss_rate() * 100.0 << " %\n";
  if (s.l1.accesses > 0) {
    std::cout << "  global miss rate: " << (static_cast<double>(s.l2.misses) / s.l1.accesses) * 100.0 << " %\n";
  }
  std::cout << "  evictions : " << s.l2.evictions << " (" << s.l2.writebacks << " dirty write-backs to DRAM)\n";

  std::cout << "\n[Main Memory (DRAM)]\n"
            << "  transfers : " << s.memory_accesses() << " (" << s.memory_reads << " reads/fills, " << s.memory_writes << " writes/writebacks)\n";

  std::cout << "\n[Performance Metric]\n"
            << "  AMAT      : " << std::setprecision(4) << h.amat() << " cycles\n"
            << "  formula   : AMAT = L1_hit + L1_miss_rate * (L2_hit + L2_miss_rate * mem_penalty)\n";
}

void print_hierarchy_csv(const Options& o, const CacheHierarchy& h) {
  const auto& l1_cfg = h.l1().config();
  const auto& l2_cfg = h.l2().config();
  const auto& s = h.stats();
  if (o.header) {
    std::cout << "l1_size,l1_ways,l2_size,l2_ways,workload,n,order,tile,l1_accesses,l1_hits,l1_misses,l1_hit_rate,"
                 "l2_accesses,l2_hits,l2_misses,l2_hit_rate,mem_reads,mem_writes,amat\n";
  }
  std::cout << l1_cfg.size_bytes << ',' << l1_cfg.effective_ways() << ','
            << l2_cfg.size_bytes << ',' << l2_cfg.effective_ways() << ','
            << workload_label(o) << ','
            << (o.gen_matmul ? std::to_string(o.matmul.n) : "") << ',' << (o.gen_matmul ? to_string(o.matmul.order) : "") << ','
            << (o.gen_matmul && o.matmul.order == LoopOrder::Blocked ? std::to_string(o.matmul.tile) : "") << ','
            << s.l1.accesses << ',' << s.l1.hits << ',' << s.l1.misses << ','
            << std::setprecision(8) << s.l1.hit_rate() << ','
            << s.l2.accesses << ',' << s.l2.hits << ',' << s.l2.misses << ','
            << s.l2.hit_rate() << ','
            << s.memory_reads << ',' << s.memory_writes << ','
            << h.amat() << '\n';
}

void print_hierarchy_json(const Options& o, const CacheHierarchy& h) {
  const auto& l1_cfg = h.l1().config();
  const auto& l2_cfg = h.l2().config();
  const auto& s = h.stats();
  const auto& lat = h.config().latencies;

  std::cout << std::setprecision(8) << "{\n"
            << "  \"hierarchy\": {\n"
            << "    \"policy\": \"NINE\",\n"
            << "    \"latencies\": {\"l1_hit\": " << lat.l1_hit_cycles << ", \"l2_hit\": " << lat.l2_hit_cycles
            << ", \"mem_penalty\": " << lat.mem_penalty_cycles << "},\n"
            << "    \"l1\": {\"size_bytes\": " << l1_cfg.size_bytes << ", \"block_bytes\": " << l1_cfg.block_bytes
            << ", \"ways\": " << l1_cfg.effective_ways() << ", \"sets\": " << l1_cfg.num_sets()
            << ", \"mapping\": \"" << l1_cfg.mapping_name() << "\", \"policy\": \"" << to_string(l1_cfg.policy) << "\"},\n"
            << "    \"l2\": {\"size_bytes\": " << l2_cfg.size_bytes << ", \"block_bytes\": " << l2_cfg.block_bytes
            << ", \"ways\": " << l2_cfg.effective_ways() << ", \"sets\": " << l2_cfg.num_sets()
            << ", \"mapping\": \"" << l2_cfg.mapping_name() << "\", \"policy\": \"" << to_string(l2_cfg.policy) << "\"}\n"
            << "  },\n"
            << "  \"workload\": {\"kind\": \"" << workload_label(o) << "\"";
  if (o.gen_matmul) std::cout << ", \"n\": " << o.matmul.n << ", \"order\": \"" << to_string(o.matmul.order) << "\", \"tile\": " << o.matmul.tile;
  std::cout << "},\n"
            << "  \"l1_stats\": {\"accesses\": " << s.l1.accesses << ", \"reads\": " << s.l1.reads << ", \"writes\": " << s.l1.writes
            << ", \"hits\": " << s.l1.hits << ", \"misses\": " << s.l1.misses << ", \"hit_rate\": " << s.l1.hit_rate()
            << ", \"miss_rate\": " << s.l1.miss_rate()
            << ", \"compulsory\": " << s.l1.compulsory << ", \"capacity\": " << s.l1.capacity << ", \"conflict\": " << s.l1.conflict
            << ", \"evictions\": " << s.l1.evictions << ", \"writebacks\": " << s.l1.writebacks << "},\n"
            << "  \"l2_stats\": {\"accesses\": " << s.l2.accesses << ", \"reads\": " << s.l2.reads << ", \"writes\": " << s.l2.writes
            << ", \"hits\": " << s.l2.hits << ", \"misses\": " << s.l2.misses << ", \"hit_rate\": " << s.l2.hit_rate()
            << ", \"miss_rate\": " << s.l2.miss_rate()
            << ", \"evictions\": " << s.l2.evictions << ", \"writebacks\": " << s.l2.writebacks << "},\n"
            << "  \"memory\": {\"accesses\": " << s.memory_accesses() << ", \"reads\": " << s.memory_reads << ", \"writes\": " << s.memory_writes << "},\n"
            << "  \"amat\": {\"l1_hit\": " << lat.l1_hit_cycles << ", \"l2_hit\": " << lat.l2_hit_cycles
            << ", \"mem_penalty\": " << lat.mem_penalty_cycles << ", \"amat_cycles\": " << h.amat() << "}\n"
            << "}\n";
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc == 1) { usage(std::cerr); return 2; }
    const Options o = parse_args(argc, argv);
    if (o.has_l2) {
      HierarchyConfig hcfg;
      hcfg.l1 = o.cache;
      hcfg.l2 = o.l2;
      hcfg.latencies = o.latencies;
      CacheHierarchy hierarchy(hcfg);
      auto sink = [&](std::uint64_t addr, bool w) { hierarchy.access(addr, w); };
      if (o.gen_matmul) generate_matmul_trace(o.matmul, sink);
      else read_trace_file(o.trace_path, sink);

      if (o.format == "csv") print_hierarchy_csv(o, hierarchy);
      else if (o.format == "json") print_hierarchy_json(o, hierarchy);
      else print_hierarchy_text(o, hierarchy);
    } else {
      Cache cache(o.cache);
      auto sink = [&](std::uint64_t addr, bool w) { cache.access(addr, w); };
      if (o.gen_matmul) generate_matmul_trace(o.matmul, sink);
      else read_trace_file(o.trace_path, sink);

      if (o.format == "csv") print_csv(o, cache);
      else if (o.format == "json") print_json(o, cache);
      else print_text(o, cache);
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "cachesim: error: " << e.what() << "\n";
    return 2;
  }
}
