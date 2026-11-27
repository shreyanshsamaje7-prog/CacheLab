# Interview Notes for CacheLab

## 1. 30-Second Elevator Pitch

"I developed **CacheLab**, a C++17 memory hierarchy simulator and performance analyzer. It models single-level and two-level (L1 + L2) cache hierarchies with configurable geometries, replacement policies (LRU, FIFO, Random), write-back/write-allocate handling, and 3C miss classification (compulsory, capacity, conflict) via an $O(1)$ shadow LRU cache. It computes Average Memory Access Time (AMAT) and pairs with a real matrix multiplication benchmark suite (evaluating `ijk`, `ikj`, `jki`, `blocked`, and transposed `ijk_bt` across `-O0` through `-O3 -march=native`). The engineering discipline emphasizes never conflating simulated ideal figures with real hardware timings, explaining where and why microarchitectural effects diverge."

---

## 2. Deep Dive: Key Concepts & Explanations

### 1. What problem CacheLab solves
Modern CPU execution cores operate in fractions of a nanosecond, whereas off-chip DRAM accesses take tens to hundreds of nanoseconds (the "Memory Wall"). CacheLab demonstrates and quantifies how memory access patterns, cache sizing, associativity, and hierarchy parameters directly dictate software performance.

### 2. Why cache memory matters
SRAM caches bridge the latency and bandwidth gap between CPU registers and DRAM:
- **Spatial locality**: Accessing memory address $A$ implies addresses near $A$ will likely be accessed soon (exploited by multi-word cache lines, typically 64 bytes).
- **Temporal locality**: Accessing address $A$ implies $A$ will likely be accessed again soon (exploited by retaining recently accessed blocks in fast SRAM).

### 3. How the simulator determines a hit or miss
For an incoming 64-bit physical byte address:
$$\text{offset\_bits} = \log_2(\text{block\_bytes}), \quad \text{index\_bits} = \log_2(\text{num\_sets})$$
1. **Offset**: $\text{addr} \pmod{\text{block\_bytes}}$ selects the byte within the line.
2. **Set Index**: $(\text{addr} \gg \text{offset\_bits}) \pmod{\text{num\_sets}}$ selects the set.
3. **Tag**: $\text{addr} \gg (\text{offset\_bits} + \text{index\_bits})$ uniquely identifies the memory block.
The cache checks the tags of all valid lines in the indexed set:
- **Hit**: A valid line matches the tag. Timestamps (`last_used`) update for LRU. If write, line is marked `dirty`.
- **Miss**: No matching tag. A victim is chosen according to policy (LRU / FIFO / Random). If the victim is dirty, it is written back. The line is then allocated with the requested tag.

### 4. How L1 and L2 interact
CacheLab implements a **Non-inclusive / Non-exclusive (NINE)** hierarchy:
- CPU memory requests query L1 first.
- **L1 Hit**: Data is serviced in L1 hit time ($t_{\text{L1}}$); L2 is not accessed.
- **L1 Miss**:
  1. If L1 evicts a dirty line, that line is written back to L2 as a write access (`l1_writeback_to_l2`).
  2. The requested block is fetched through L2 as a read access.
  3. If L2 hits, block is served to L1 in L2 hit time ($t_{\text{L2}}$).
  4. If L2 misses, the block is fetched from DRAM (`memory_reads++`). If L2 evicts a dirty line, it writes back to DRAM (`memory_writes++`).
- **Why NINE?** Strict inclusion requires back-invalidating L1 whenever L2 evicts, causing cache thrashing if L2 associativity is modest. Strict exclusion requires swap buffers on every access. NINE avoids both complexities, matching AMD Zen L1/L2 client core architectures.

### 5. How AMAT is calculated
Average Memory Access Time (AMAT) models effective access latency per memory operation:
$$\text{AMAT} = t_{\text{L1}} + m_{\text{L1}} \times (t_{\text{L2}} + m_{\text{L2\_local}} \times t_{\text{mem}})$$
- $t_{\text{L1}}$: L1 hit latency (e.g., 4 cycles).
- $m_{\text{L1}}$: L1 miss rate ($\text{L1 misses} / \text{L1 accesses}$).
- $t_{\text{L2}}$: L2 hit latency (e.g., 14 cycles).
- $m_{\text{L2\_local}}$: L2 local miss rate ($\text{L2 misses} / \text{L2 accesses}$).
- $t_{\text{mem}}$: Main memory access penalty (e.g., 150 cycles).

### 6. Why matrix multiplication loop order affects performance
Multiplying $C_{i,j} += A_{i,k} \times B_{k,j}$ with row-major memory layouts:
- **`ikj` (Unit stride)**: Inner loop index is $j$. Both $B[k][j]$ and $C[i][j]$ increment consecutively by 8 bytes. Every 64-byte line fetched from memory satisfies 8 consecutive iterations (1 miss every 8 accesses $\rightarrow \sim 96.8\%$ hit rate).
- **`jki` (Stride-N)**: Inner loop index is $i$. Both $A[i][k]$ and $C[i][j]$ stride by an entire row ($N \times 8$ bytes). Only one 8-byte element per 64-byte cache line is used before the line is evicted ($\sim 49.6\%$ hit rate, massive memory stall).
- **`blocked` (Tiled)**: Breaks matrices into $T \times T$ sub-blocks that fit completely within cache capacity, reusing data before eviction.

### 7. How the real benchmark differs from simulation
1. **Out-of-Order Execution**: Real CPUs overlap memory latency with instruction execution via reorder buffers and non-blocking caches (hit-under-miss).
2. **Registers & Vectorization**: The simulator models raw memory accesses; compiler `-O3` places variables into AVX2/AVX-512 vector registers, eliminating memory traffic entirely.
3. **Hardware Prefetchers**: Modern hardware (e.g., AMD Zen / Intel Core) detects streaming strides and prefetches lines into L2/L1 before access.

### 8. Why hardware measurements may differ from simulated results
- In `jki`, the simulator reports a $\sim 50\%$ miss rate because it lacks a stride prefetcher; on real hardware with aggressive stride prefetchers, measured miss rates can be lower, though throughput remains constrained by bandwidth.
- Simulated caches model isolated access streams without operating system context switches, TLB page walks, or thread contention.

### 9. Key implementation decisions and trade-offs
- **$O(1)$ Shadow LRU Cache for 3C classification**: Uses an `std::list` + `std::unordered_map` hash table to simulate an ideal fully-associative cache of identical capacity in constant time per access.
- **Separate Benchmark Binaries**: Rather than passing runtime flags, separate binaries (`matmul_bench_O0`, `O1`, `O2`, `O3`, `O3native`) are compiled with explicit optimization flags so compiler inlining and vectorization decisions are unperturbed.
- **Verification Before Timing**: Every benchmark run computes an element-wise checksum against reference `ijk` results before reporting timings.

### 10. Limitations and future improvements
- Currently models data accesses only (unified instruction/data or split L1i is a natural next step).
- Single-threaded core model (no multi-core snooping or MESI coherence protocol).
- Next roadmap extensions: Tree-PLRU replacement, stride prefetcher simulation, and Valgrind trace parsing.

---

## 3. High-Yield Interview Q&A (Targeted for AMD / Systems)

#### Q1: "Walk me through how an address maps to a cache set and tag."
**Answer:** "The address is split into offset, set index, and tag using bit shifts and masks. With power-of-two geometries, if line size is 64 bytes, the lowest 6 bits ($\log_2 64$) form the offset. If there are 64 sets, the next 6 bits ($\log_2 64$) form the set index. The remaining upper bits form the tag. The set index addresses the set in $O(1)$, and all tags within that set are compared in parallel."

#### Q2: "What are the 3 C's of cache misses and how did you implement their classification?"
**Answer:**
1. **Compulsory (Cold)**: First time a block is ever touched.
2. **Capacity**: Miss occurs even in a fully associative cache of the same capacity due to working set size.
3. **Conflict**: Miss occurs because too many blocks map to the same set, even though total cache capacity was sufficient.
"In CacheLab, I maintain an $O(1)$ LRU shadow table of identical capacity. If an address was never seen before $\rightarrow$ Compulsory. Else, if the shadow cache also misses $\rightarrow$ Capacity. Else, it is a Conflict miss."

#### Q3: "What is the difference between Write-Back/Write-Allocate and Write-Through/No-Write-Allocate?"
**Answer:** "In Write-Back with Write-Allocate (implemented in CacheLab), a write miss brings the block into cache and marks it dirty. Writes update cache SRAM directly and only touch the next level or DRAM when the dirty line is evicted. In Write-Through, every write immediately updates the lower level, consuming memory bus bandwidth."

#### Q4: "Why might higher associativity sometimes hurt hit rate under LRU?"
**Answer:** "LRU suffers from pathological cyclic access patterns when working set size is $N+1$ and associativity is $N$. For example, repeatedly accessing 5 lines that map to a 4-way set causes a 100% miss rate under LRU, whereas lower associativity or random replacement might preserve some lines."

#### Q5: "What is the AMAT formula for a two-level hierarchy and what do the terms mean?"
**Answer:** "$\text{AMAT} = t_{\text{L1}} + m_{\text{L1}} \times (t_{\text{L2}} + m_{\text{L2\_local}} \times t_{\text{mem}})$. $t_{\text{L1}}$ is the L1 hit latency, $m_{\text{L1}}$ is the L1 miss rate, $t_{\text{L2}}$ is L2 hit latency, $m_{\text{L2\_local}}$ is the local miss rate of L2 ($\text{L2 misses} / \text{L2 accesses}$), and $t_{\text{mem}}$ is DRAM latency. It accounts for the fact that only accesses missing L1 experience L2 latency, and only those missing both reach main memory."
