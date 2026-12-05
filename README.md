# MyAlloc

A custom general-purpose memory allocator for C/C++ built from first principles: arenas, slabs,
size classes, bitmaps and per-thread caches. The single-threaded fast path is tuned to beat
glibc `malloc` on common allocation workloads; the multi-threaded path is actively in progress
in a separate branch (see [Roadmap](docs/roadmap.md)).

> **Status:** portfolio project, single-thread only. The allocator is used through `__malloc`/`__free`
> from the internal headers. Details in [docs/limitations.md](docs/limitations.md).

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

Note: the per-thread cache (`src/internal/tcache.hpp`) exists as data structures
and is wired into the `__malloc`/`__free` entry points, but the *fast-path
consumption* of the tcache is part of the multithreading work and is not active
on this branch yet.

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
* 🚧 multithreading: in progress in a separate branch (shared backend is not synchronized yet);
* 📋 NUMA awareness, thread-exit reclamation, lock-free cross-thread handoff: see
  [docs/roadmap.md](docs/roadmap.md);
* ✋ known limitations: [docs/limitations.md](docs/limitations.md).

## Project provenance (how and by whom)

This project is **human-designed and human-implemented**, with AI assistance for
documentation only:

* **Design and implementation: human.** The allocator architecture (arena/slab/
  size-class/tcache design), the C++ implementation, the benchmarks, the
  profiling and the debugging of the single-threaded fast path are all original
  work by Cristiano (the author). Every design decision — size-class
  progression, bitmap lookup strategy, arena reuse — comes from the author's
  analysis and experimentation.
* **Documentation: AI-assisted.** The README, the `docs/` pages and the code
  comments were drafted and polished with the help of an AI assistant to
  produce clear, consistent English prose; the technical content is authored and
  reviewed by the human author.

In short: **a human-designed, human-implemented project, documented with AI
assistance.**

## License

Distributed under the MIT License. See [LICENSE](LICENSE) for more information.