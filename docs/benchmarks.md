# MyAlloc — Benchmarks

Methodology and results comparing `myalloc` against glibc `malloc`.

**Authorship.** The benchmarks, workloads and profiling methodology are the
author's; this document was drafted and polished with AI assistance (see the
[README](../README.md#project-provenance-how-and-by-whom)).

---

## How to reproduce

Three build types are supported (`CMakeLists.txt`):

```bash
# Release (O3 + symbols for VTune)
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)

# Debug (guard pages) — correctness only
cmake -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug -j$(nproc)

# Bench (O3, no symbols) — maximum throughput
cmake -B build-bench -DCMAKE_BUILD_TYPE=Bench
cmake --build build-bench -j$(nproc)
```

Run:

```bash
./build/bin/bench        # single-thread, myalloc vs glibc
./build-bench/bin/bench  # single-thread, Bench build
```

`bench` is deterministic: allocator-independent RNG seeded the same for both
allocators, so `myalloc` and glibc replay the exact same sequence of sizes and
free patterns. Median of the runs is reported.

### Single-thread (myalloc vs glibc)

TBD — numbers to be filled after running the benchmark on the reference
machine. The workload is a mix of allocation sizes with churn (free + re-alloc),
measured in median milliseconds per run.

### Multithread

The multithreaded benchmark (`bench_mt`) lives in the `multithreading` branch,
where it is still a work in progress. The allocator on this branch is not
thread-safe: concurrent allocation on the shared backend is undefined behavior.
The glibc baseline there always runs safely. See the [roadmap](roadmap.md).

---

## Profiling (VTune / perf)

`test_vtune` is a dedicated VTune target (`O3 -g -fno-omit-frame-pointer`):

```bash
# Intel VTune
source /opt/intel/oneapi/setvars.sh
vtune -collect hotspots ./build/bin/test_vtune

# perf, call graphs
perf record -g ./build/bin/test_vtune
perf report
```

Known profile observation (Release build): first-touch page faults of freshly
mapped arena pages dominate — about 67% of samples in `memset` /
`asm_exc_page_fault` → `handle_mm_fault`. This is expected behavior for a
demand-paged arena allocator, and it is one of the reasons the arena reuse cache
and (later) `MAP_POPULATE` / pre-touch exist. See
[limitations.md](limitations.md).

---

## Design philosophy

All architectural decisions must be validated experimentally. Important
metrics: allocation latency, free latency, throughput, cache misses, branch
misses, memory overhead, fragmentation, number of arenas created. The allocator
should not optimize theoretical cases at the expense of real workloads.