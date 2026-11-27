// matmul_bench - times the CacheLab matrix-multiplication kernels.
//
// Output is CSV on stdout (one row per kernel) so the Python tooling and
// `perf stat` wrappers can consume it. The compiler optimisation level is a
// property of how this binary was built; pass it with --label so it is
// recorded in the output.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "cachelab/matmul.hpp"

#ifdef _WIN32
#include <windows.h>
struct BenchmarkTimer {
  LARGE_INTEGER freq;
  LARGE_INTEGER start;
  BenchmarkTimer() {
    QueryPerformanceFrequency(&freq);
  }
  void tic() { QueryPerformanceCounter(&start); }
  double toc_ms() const {
    LARGE_INTEGER stop;
    QueryPerformanceCounter(&stop);
    return static_cast<double>(stop.QuadPart - start.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
  }
};
#else
struct BenchmarkTimer {
  std::chrono::steady_clock::time_point start;
  void tic() { start = std::chrono::steady_clock::now(); }
  double toc_ms() const {
    const auto stop = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(stop - start).count();
  }
};
#endif

using namespace cachelab;

namespace {

void usage(std::ostream& os) {
  os << "Usage: matmul_bench [options]\n"
        "  --n N              matrix dimension                       (default 512)\n"
        "  --reps R           timed repetitions per kernel           (default 5)\n"
        "  --warmup W         untimed warm-up runs per kernel        (default 1)\n"
        "  --tile T           tile edge for the blocked kernel       (default 32)\n"
        "  --kernels a,b,c    subset to run (default: all) - ijk,ikj,jki,blocked,ijk_bt\n"
        "  --label TEXT       build label recorded in the output     (default 'unlabeled')\n"
        "  --no-verify        skip the correctness check against the ijk kernel\n"
        "  --no-header        omit the CSV header\n"
        "  --list             list available kernels\n";
}

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, sep))
    if (!item.empty()) out.push_back(item);
  return out;
}

std::size_t to_size(const std::string& flag, const std::string& v) {
  try {
    std::size_t used = 0;
    const auto x = std::stoull(v, &used, 10);
    if (used != v.size()) throw std::invalid_argument("x");
    return static_cast<std::size_t>(x);
  } catch (const std::exception&) {
    throw std::invalid_argument("invalid value '" + v + "' for " + flag);
  }
}

}  // namespace

int main(int argc, char** argv) {
  try {
    std::size_t n = 512, reps = 5, warmup = 1, tile = 32;
    std::vector<std::string> selected;
    std::string label = "unlabeled";
    bool verify = true, header = true;

    for (int i = 1; i < argc; ++i) {
      const std::string a = argv[i];
      auto next = [&]() -> std::string {
        if (i + 1 >= argc) throw std::invalid_argument("missing value for " + a);
        return argv[++i];
      };
      if (a == "--help" || a == "-h") { usage(std::cout); return 0; }
      else if (a == "--list") { for (const auto& k : kernels()) std::cout << k.name << "\t" << k.description << "\n"; return 0; }
      else if (a == "--n") n = to_size(a, next());
      else if (a == "--reps") reps = to_size(a, next());
      else if (a == "--warmup") warmup = to_size(a, next());
      else if (a == "--tile") tile = to_size(a, next());
      else if (a == "--kernels") selected = split(next(), ',');
      else if (a == "--label") label = next();
      else if (a == "--no-verify") verify = false;
      else if (a == "--no-header") header = false;
      else throw std::invalid_argument("unknown option '" + a + "' (try --help)");
    }
    if (n == 0 || reps == 0) throw std::invalid_argument("--n and --reps must be positive");

    std::vector<const Kernel*> run;
    if (selected.empty()) {
      for (const auto& k : kernels()) run.push_back(&k);
    } else {
      for (const auto& name : selected) {
        const Kernel* k = find_kernel(name);
        if (!k) throw std::invalid_argument("unknown kernel '" + name + "' (try --list)");
        run.push_back(k);
      }
    }

    // Deterministic, well-conditioned inputs.
    std::vector<double> A(n * n), B(n * n), C(n * n), ref;
    for (std::size_t i = 0; i < n * n; ++i) {
      A[i] = 1.0 + static_cast<double>(i % 7) * 0.25;
      B[i] = 1.0 + static_cast<double>((i * 3) % 5) * 0.125;
    }
    if (verify) {
      ref.resize(n * n);
      find_kernel("ijk")->fn(A.data(), B.data(), ref.data(), n, tile);
    }

    if (header) std::cout << "kernel,n,tile,reps,label,min_ms,median_ms,mean_ms,gflops,checksum,verified\n";

    for (const Kernel* k : run) {
      for (std::size_t w = 0; w < warmup; ++w) k->fn(A.data(), B.data(), C.data(), n, tile);

      std::vector<double> ms;
      BenchmarkTimer timer;
      for (std::size_t r = 0; r < reps; ++r) {
        timer.tic();
        k->fn(A.data(), B.data(), C.data(), n, tile);
        ms.push_back(timer.toc_ms());
      }

      // The checksum keeps the result observable so the compiler cannot discard the work.
      const double checksum = std::accumulate(C.begin(), C.end(), 0.0);
      bool ok = true;
      if (verify) {
        for (std::size_t i = 0; i < n * n; ++i)
          if (std::fabs(C[i] - ref[i]) > 1e-9 * std::max(1.0, std::fabs(ref[i]))) { ok = false; break; }
      }

      std::sort(ms.begin(), ms.end());
      const double mn = ms.front(), med = ms[ms.size() / 2];
      const double mean = std::accumulate(ms.begin(), ms.end(), 0.0) / ms.size();
      const double flops = 2.0 * n * n * n;
      std::cout << std::fixed << k->name << ',' << n << ',' << (std::string(k->name) == "blocked" ? std::to_string(tile) : "") << ','
                << reps << ',' << label << ',' << std::setprecision(4) << mn << ',' << med << ',' << mean << ','
                << std::setprecision(4) << flops / (mn * 1e6) << ',' << std::setprecision(6) << checksum << ','
                << (verify ? (ok ? "yes" : "NO") : "skipped") << '\n';
      if (!ok) { std::cerr << "matmul_bench: kernel '" << k->name << "' produced a result that differs from ijk\n"; return 1; }
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "matmul_bench: error: " << e.what() << "\n";
    return 2;
  }
}
