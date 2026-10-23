// Address-trace input and synthetic workload generators for CacheLab.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace cachelab {

struct MemAccess {
  std::uint64_t address = 0;
  bool is_write = false;
};

using AccessSink = std::function<void(std::uint64_t address, bool is_write)>;

// Parses one trace line. Accepted forms (case-insensitive, '#' starts a comment):
//     R 0x7ffe1000      W 4096      0x7ffe1000   (bare address = read)
// Returns false for blank/comment lines, true if `out` was filled.
// Throws std::invalid_argument for malformed lines.
bool parse_trace_line(const std::string& line, MemAccess& out);

// Streams a trace file through `sink`; returns the number of accesses.
std::uint64_t read_trace_file(const std::string& path, const AccessSink& sink);

// ---- synthetic matrix-multiplication workload -------------------------------

enum class LoopOrder { IJK, IKJ, JIK, JKI, KIJ, KJI, Blocked };

LoopOrder parse_loop_order(const std::string& name);  // "ijk", ..., "blocked"
std::string to_string(LoopOrder order);

struct MatmulTraceParams {
  std::uint32_t n = 64;            // matrices are n x n
  LoopOrder order = LoopOrder::IJK;
  std::uint32_t tile = 16;         // tile edge, used by LoopOrder::Blocked only
  std::uint32_t elem_bytes = 8;    // sizeof(double)
};

// Emits the memory accesses of C += A*B (row-major) for each inner iteration:
//   read A[i][k], read B[k][j], read C[i][j], write C[i][j]
// Every operand is treated as a memory access (no register allocation), which
// is a deliberate simplification - see docs/METHODOLOGY.md.
// Returns the number of accesses emitted (always 4 * n^3).
std::uint64_t generate_matmul_trace(const MatmulTraceParams& params, const AccessSink& sink);

}  // namespace cachelab
