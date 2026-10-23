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
        "Cache options:\n"
        "  --size BYTES      total capacity, power of two             (default 32768)\n"
        "  --block BYTES     line size, power of two                  (default 64)\n"
        "  --ways N          1 = direct-mapped, 0 = fully associative (default 8)\n"
        "  --policy P        lru | fifo | random                      (default lru)\n"
        "  --no-classify     skip 3C miss classification (faster)\n\n"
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

struct Options {
  CacheConfig cache;
  std::string trace_path;
  bool gen_matmul = false;
  MatmulTraceParams matmul;
  std::string format = "text";
  bool header = true;
};

Options parse_args(int argc, char** argv) {
  Options o;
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
    else if (a == "--trace") o.trace_path = next();
    else if (a == "--gen") { const std::string w = next(); if (w != "matmul") throw std::invalid_argument("unknown generator '" + w + "' (only 'matmul')"); o.gen_matmul = true; }
    else if (a == "--n") o.matmul.n = static_cast<std::uint32_t>(parse_u64(a, next()));
    else if (a == "--order") o.matmul.order = parse_loop_order(next());
    else if (a == "--tile") o.matmul.tile = static_cast<std::uint32_t>(parse_u64(a, next()));
    else if (a == "--format") o.format = next();
    else if (a == "--no-header") o.header = false;
    else throw std::invalid_argument("unknown option '" + a + "' (try --help)");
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

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc == 1) { usage(std::cerr); return 2; }
    const Options o = parse_args(argc, argv);
    Cache cache(o.cache);
    auto sink = [&](std::uint64_t addr, bool w) { cache.access(addr, w); };
    if (o.gen_matmul) generate_matmul_trace(o.matmul, sink);
    else read_trace_file(o.trace_path, sink);

    if (o.format == "csv") print_csv(o, cache);
    else if (o.format == "json") print_json(o, cache);
    else print_text(o, cache);
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "cachesim: error: " << e.what() << "\n";
    return 2;
  }
}
