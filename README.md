# MyAlloc

A custom general-purpose memory allocator for C/C++ built from first principles: arenas, slabs,
size classes, bitmaps and thread-local caches. The single-threaded fast path is tuned to beat
glibc `malloc` on common allocation workloads; the multi-threaded path is actively in progress
(see [Roadmap](docs/roadmap.md)).

> **Status:** portfolio project, single-thread only. Concurrent allocation on the shared backend
> is **not** thread-safe yet. Details in [docs/limitations.md](docs/limitations.md).

## What it is

`myalloc` is a memory allocator written for the **small allocation range (0–16 KB)**, where real
workloads spend most of their time, with dedicated strategies for medium (16 KB–512 KB),
big (512 KB–8 MB) and huge (> 8 MB) requests. The design priorities are:

* O(1) allocation and free on the fast paths;
* bounded fragmentation (≈1.5× size-class progression);
* high locality (arena-per-class layout);
* aggressive reuse before going back to the OS (two-level bitmap slab cache, arena reuse cache,
  free lists for medium/big);
* measurable: every design decision is validated against benchmarks and profiles.

Architecture overview:

```
malloc(size)
        |
        v
 thread-local Tcache
 (small: <= 1 MB cached, medium: <= 8 MB cached)
        |
        | miss / budget exhausted
        v
 +----------------+----------------+----------------+----------------+
 |                |                |                |                |
 v                v                v                v                |
 Small            Medium           Big              Huge             |
 allocator        allocator        allocator        allocations      |
 <= 16 KB         16 KB - 512 KB   512 KB - 8 MB    > 8 MB          |
 arena+slab       span arena       mmap +           direct           |
 + size class     + unit bitmap    per-class        mmap/munmap      |
                  + coalescing     free list
```

Full details: [docs/design.md](docs/design.md)

## Repository layout

```
include/            public headers (myalloc.h, myalloc_attributes.h)
src/                allocator implementation
  internal/         headers: arena, slab, tcache, free lists, size classes
test/               benchmarks, correctness tests, profiling targets
CMakeLists.txt      build: Release / Debug / Bench
docs/               public documentation (design, roadmap, benchmarks, limitations)
```

## Building

Requirements: C++23 compiler (GCC or Clang), CMake ≥ 3.20, Linux.

```bash
# Release (default) — O3 + symbols for profiling
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)

# Debug — guard pages + internal assertions
cmake -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug -j$(nproc)

# Bench — maximum throughput, no symbols
cmake -B build-bench -DCMAKE_BUILD_TYPE=Bench
cmake --build build-bench -j$(nproc)
```

All binaries are written to `<build>/bin/`.

## Targets

| Target               | What it does                                                       |
|----------------------|--------------------------------------------------------------------|
| `myalloc`            | the allocator (static library)                                      |
| `bench`              | single-threaded benchmark, myalloc vs glibc                         |
| `test_correctness`   | correctness tests (Debug build, guard pages enabled)                |
| `test_vtune`         | workload for Intel VTune profiling (O3 + frame pointers)            |
| `bench_mt`           | multi-threaded benchmark (myalloc vs glibc, N threads × working set)|

## Using the API

The `malloc`/`free` symbol interposition is not active yet (the declarations in
`include/myalloc.h` are commented out). For now the allocator is used from C++
through the internal headers:

```cpp
#include "src/internal/myalloc_internal.hpp"

void* p = __malloc(size);   // allocate
__free(p);                  // free
```

`calloc`/`realloc` are not implemented (they return `nullptr`).

## Running the tests and benchmarks

```bash
./build-debug/bin/test_correctness     # correctness suite
./build/bin/bench                      # myalloc vs glibc comparison
./build-bench/bin/bench                # same, Bench build
```

Benchmark numbers and methodology: [docs/benchmarks.md](docs/benchmarks.md)

## Project status and roadmap

* ✅ single-threaded allocator, fast paths O(1), correctness suite, benchmarks vs glibc;
* 🚧 multithreading: the fast path is `thread_local`, the shared backend is not synchronized yet;
* 📋 NUMA awareness, thread-exit reclamation, lock-free cross-thread handoff: see
  [docs/roadmap.md](docs/roadmap.md);
* ✋ known limitations (including cross-thread free of tcache blocks):
  [docs/limitations.md](docs/limitations.md).

## License

Distributed under the MIT License. See [LICENSE](LICENSE) for more information.