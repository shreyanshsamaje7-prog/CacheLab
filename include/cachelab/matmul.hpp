// Matrix-multiplication kernels used by the CacheLab benchmark.
// All kernels compute C = A * B for square, row-major n x n double matrices
// and overwrite C (it is zeroed first, so kernels are interchangeable).
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cachelab {

using KernelFn = void (*)(const double* A, const double* B, double* C, std::size_t n, std::size_t tile);

struct Kernel {
  const char* name;
  const char* description;
  KernelFn fn;
};

// ijk, ikj, jki, blocked (ikj inside tiles), ijk_bt (B transposed first).
const std::vector<Kernel>& kernels();
const Kernel* find_kernel(const std::string& name);

}  // namespace cachelab
