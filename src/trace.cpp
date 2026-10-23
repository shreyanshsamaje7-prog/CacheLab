#include "cachelab/trace.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace cachelab {

bool parse_trace_line(const std::string& raw, MemAccess& out) {
  std::string line = raw.substr(0, raw.find('#'));
  std::istringstream iss(line);
  std::string first;
  if (!(iss >> first)) return false;  // blank or comment-only

  bool is_write = false;
  std::string addr_text;
  if (first == "R" || first == "r" || first == "L" || first == "l") {
    if (!(iss >> addr_text)) throw std::invalid_argument("missing address in trace line: '" + raw + "'");
  } else if (first == "W" || first == "w" || first == "S" || first == "s") {
    is_write = true;
    if (!(iss >> addr_text)) throw std::invalid_argument("missing address in trace line: '" + raw + "'");
  } else {
    addr_text = first;  // bare address
  }

  std::string extra;
  if (iss >> extra) throw std::invalid_argument("unexpected token '" + extra + "' in trace line: '" + raw + "'");

  try {
    std::size_t used = 0;
    const std::uint64_t value = std::stoull(addr_text, &used, 0);  // base auto-detect: 0x.., 0.., decimal
    if (used != addr_text.size()) throw std::invalid_argument("trailing characters");
    out.address = value;
    out.is_write = is_write;
  } catch (const std::exception&) {
    throw std::invalid_argument("bad address '" + addr_text + "' in trace line: '" + raw + "'");
  }
  return true;
}

std::uint64_t read_trace_file(const std::string& path, const AccessSink& sink) {
  std::ifstream in(path);
  if (!in) throw std::runtime_error("cannot open trace file: " + path);
  std::string line;
  std::uint64_t count = 0, lineno = 0;
  MemAccess a;
  while (std::getline(in, line)) {
    ++lineno;
    try {
      if (parse_trace_line(line, a)) { sink(a.address, a.is_write); ++count; }
    } catch (const std::invalid_argument& e) {
      throw std::invalid_argument(path + ":" + std::to_string(lineno) + ": " + e.what());
    }
  }
  return count;
}

LoopOrder parse_loop_order(const std::string& name) {
  std::string s = name;
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
  if (s == "ijk") return LoopOrder::IJK;
  if (s == "ikj") return LoopOrder::IKJ;
  if (s == "jik") return LoopOrder::JIK;
  if (s == "jki") return LoopOrder::JKI;
  if (s == "kij") return LoopOrder::KIJ;
  if (s == "kji") return LoopOrder::KJI;
  if (s == "blocked") return LoopOrder::Blocked;
  throw std::invalid_argument("unknown loop order '" + name + "' (ijk, ikj, jik, jki, kij, kji, blocked)");
}

std::string to_string(LoopOrder order) {
  switch (order) {
    case LoopOrder::IJK: return "ijk";
    case LoopOrder::IKJ: return "ikj";
    case LoopOrder::JIK: return "jik";
    case LoopOrder::JKI: return "jki";
    case LoopOrder::KIJ: return "kij";
    case LoopOrder::KJI: return "kji";
    case LoopOrder::Blocked: return "blocked";
  }
  return "?";
}

std::uint64_t generate_matmul_trace(const MatmulTraceParams& p, const AccessSink& sink) {
  const std::uint64_t n = p.n, e = p.elem_bytes;
  if (n == 0) return 0;
  auto align_up = [](std::uint64_t x, std::uint64_t a) { return (x + a - 1) / a * a; };

  // Three contiguous, page-aligned row-major matrices.
  const std::uint64_t bytes = align_up(n * n * e, 4096);
  const std::uint64_t base_a = 0x10000000ULL;
  const std::uint64_t base_b = base_a + bytes;
  const std::uint64_t base_c = base_b + bytes;

  std::uint64_t count = 0;
  auto body = [&](std::uint64_t i, std::uint64_t j, std::uint64_t k) {
    const std::uint64_t c_addr = base_c + (i * n + j) * e;
    sink(base_a + (i * n + k) * e, false);
    sink(base_b + (k * n + j) * e, false);
    sink(c_addr, false);
    sink(c_addr, true);
    count += 4;
  };

  switch (p.order) {
    case LoopOrder::IJK: for (std::uint64_t i = 0; i < n; ++i) for (std::uint64_t j = 0; j < n; ++j) for (std::uint64_t k = 0; k < n; ++k) body(i, j, k); break;
    case LoopOrder::IKJ: for (std::uint64_t i = 0; i < n; ++i) for (std::uint64_t k = 0; k < n; ++k) for (std::uint64_t j = 0; j < n; ++j) body(i, j, k); break;
    case LoopOrder::JIK: for (std::uint64_t j = 0; j < n; ++j) for (std::uint64_t i = 0; i < n; ++i) for (std::uint64_t k = 0; k < n; ++k) body(i, j, k); break;
    case LoopOrder::JKI: for (std::uint64_t j = 0; j < n; ++j) for (std::uint64_t k = 0; k < n; ++k) for (std::uint64_t i = 0; i < n; ++i) body(i, j, k); break;
    case LoopOrder::KIJ: for (std::uint64_t k = 0; k < n; ++k) for (std::uint64_t i = 0; i < n; ++i) for (std::uint64_t j = 0; j < n; ++j) body(i, j, k); break;
    case LoopOrder::KJI: for (std::uint64_t k = 0; k < n; ++k) for (std::uint64_t j = 0; j < n; ++j) for (std::uint64_t i = 0; i < n; ++i) body(i, j, k); break;
    case LoopOrder::Blocked: {
      const std::uint64_t t = std::max<std::uint32_t>(p.tile, 1);
      for (std::uint64_t ii = 0; ii < n; ii += t)
        for (std::uint64_t kk = 0; kk < n; kk += t)
          for (std::uint64_t jj = 0; jj < n; jj += t)
            for (std::uint64_t i = ii; i < std::min(ii + t, n); ++i)
              for (std::uint64_t k = kk; k < std::min(kk + t, n); ++k)
                for (std::uint64_t j = jj; j < std::min(jj + t, n); ++j) body(i, j, k);
      break;
    }
  }
  return count;
}

}  // namespace cachelab
