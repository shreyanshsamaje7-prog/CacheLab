#include "cachelab/matmul.hpp"

#include <algorithm>
#include <cstring>

namespace cachelab {
namespace {

// Textbook order. The inner loop walks B down a column: stride n*8 bytes,
// i.e. poor spatial locality on B.
void mm_ijk(const double* A, const double* B, double* C, std::size_t n, std::size_t) {
  std::memset(C, 0, n * n * sizeof(double));
  for (std::size_t i = 0; i < n; ++i)
    for (std::size_t j = 0; j < n; ++j) {
      double sum = 0.0;
      for (std::size_t k = 0; k < n; ++k) sum += A[i * n + k] * B[k * n + j];
      C[i * n + j] = sum;
    }
}

// Inner loop walks B and C along a row: unit stride, good spatial locality
// and trivially vectorisable.
void mm_ikj(const double* A, const double* B, double* C, std::size_t n, std::size_t) {
  std::memset(C, 0, n * n * sizeof(double));
  for (std::size_t i = 0; i < n; ++i)
    for (std::size_t k = 0; k < n; ++k) {
      const double a = A[i * n + k];
      for (std::size_t j = 0; j < n; ++j) C[i * n + j] += a * B[k * n + j];
    }
}

// Worst loop order for row-major data: the inner loop strides through both
// A and C by whole rows.
void mm_jki(const double* A, const double* B, double* C, std::size_t n, std::size_t) {
  std::memset(C, 0, n * n * sizeof(double));
  for (std::size_t j = 0; j < n; ++j)
    for (std::size_t k = 0; k < n; ++k) {
      const double b = B[k * n + j];
      for (std::size_t i = 0; i < n; ++i) C[i * n + j] += A[i * n + k] * b;
    }
}

// Loop tiling: work on tile x tile sub-blocks so the working set fits in
// cache and each block is reused before being evicted (temporal locality).
void mm_blocked(const double* A, const double* B, double* C, std::size_t n, std::size_t tile) {
  std::memset(C, 0, n * n * sizeof(double));
  const std::size_t t = std::max<std::size_t>(tile, 1);
  for (std::size_t ii = 0; ii < n; ii += t)
    for (std::size_t kk = 0; kk < n; kk += t)
      for (std::size_t jj = 0; jj < n; jj += t) {
        const std::size_t i_end = std::min(ii + t, n), k_end = std::min(kk + t, n), j_end = std::min(jj + t, n);
        for (std::size_t i = ii; i < i_end; ++i)
          for (std::size_t k = kk; k < k_end; ++k) {
            const double a = A[i * n + k];
            for (std::size_t j = jj; j < j_end; ++j) C[i * n + j] += a * B[k * n + j];
          }
      }
}

// Transpose B once (O(n^2)) so the ijk inner loop becomes two unit-stride dot-product streams.
void mm_ijk_bt(const double* A, const double* B, double* C, std::size_t n, std::size_t) {
  std::vector<double> Bt(n * n);
  for (std::size_t k = 0; k < n; ++k)
    for (std::size_t j = 0; j < n; ++j) Bt[j * n + k] = B[k * n + j];
  for (std::size_t i = 0; i < n; ++i)
    for (std::size_t j = 0; j < n; ++j) {
      double sum = 0.0;
      for (std::size_t k = 0; k < n; ++k) sum += A[i * n + k] * Bt[j * n + k];
      C[i * n + j] = sum;
    }
}

}  // namespace

const std::vector<Kernel>& kernels() {
  static const std::vector<Kernel> table = {
      {"ijk", "textbook order, strided access to B", mm_ijk},
      {"ikj", "row-wise inner loop, unit stride", mm_ikj},
      {"jki", "column-wise inner loop, worst case", mm_jki},
      {"blocked", "ikj order with loop tiling", mm_blocked},
      {"ijk_bt", "ijk with B pre-transposed", mm_ijk_bt},
  };
  return table;
}

const Kernel* find_kernel(const std::string& name) {
  for (const auto& k : kernels())
    if (name == k.name) return &k;
  return nullptr;
}

}  // namespace cachelab
