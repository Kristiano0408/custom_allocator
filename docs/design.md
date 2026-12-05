# MyAlloc — Design

This document describes the architecture of `myalloc`: a general-purpose memory
allocator optimized for the small allocation range, built around arenas,
slabs, size classes, bitmaps and a thread-local cache.

It is written for the public repository and reflects the implementation as of
the `multithreading` branch.

---

## Overview

MyAlloc is a custom general-purpose memory allocator designed to be a
performant, production-oriented alternative to the standard `malloc`
implementation. The goal is not only raw allocation speed, but a complete
allocator architecture focused on:

* low latency allocation/free paths;
* predictable complexity;
* reduced fragmentation;
* high memory locality;
* efficient reuse of already allocated memory.

The initial optimization target is the small allocation range, where real-world
workloads generate the largest number of allocations. The primary focus is:

```
0 – 16 KB
```

The remaining ranges use different strategies (span arenas, per-class free
lists, direct `mmap`), tuned through benchmarks.

---

## Architecture overview

MyAlloc splits allocations into multiple allocators by requested size. Every
allocation first tries the thread-local cache (tcache); only on a tcache miss
(or when the tcache budget is exhausted) does it fall through to the shared
global allocator.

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

 Small allocator  Medium allocator  Big allocator   Huge allocations
   <= 16 KB        16 KB - 512 KB   512 KB - 8 MB     > 8 MB
   arena+slab      span arena       mmap +            direct
   + size class    + unit bitmap    per-class         mmap / munmap
                                  free list
```

Current thresholds in code (`allocator::small|medium|big::MEMORY_THRESHOLD`):

```
small  : size <= 16 KB
medium : 16 KB < size <= 512 KB
big    : 512 KB < size <= 8 MB
huge   : size > 8 MB  (direct mmap, no free list)
```

The thresholds are configurable and are validated through performance analysis.

---

## Size classes

Small classes use a ~1.5x progression instead of power-of-two steps, capping
internal fragmentation at ~33% per class for random workloads:

```
16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512,
768, 1024, 1536, 2048, 3072, 4096, 6144, 8192, 12288, 16384   (21 classes)
```

Medium classes step by exactly one 32 KB allocation unit (32 KB – 768 KB,
24 classes). Class index `i` always occupies `i + 1` units, so class index and
unit count are interchangeable. Classes above the 512 KB entry threshold exist
to give coalescing headroom.

Big classes (8): `768 KB, 1 MB, 1.5 MB, 2 MB, 3 MB, 4 MB, 6 MB, 8 MB`.

The small path resolves `size -> class` through a constexpr lookup table
(`size_class_lookup`, 16385 entries) in O(1), avoiding branch misprediction;
`lower_bound` is only a fallback.

---

## Arenas

Small allocations are managed inside arenas obtained from the operating system.

Current arena size: **8 MB** (256 KB for tcache arenas).

Reasons:

* amortize `mmap` overhead;
* reduce kernel interactions;
* improve locality;
* contain multiple slabs.

An arena contains slabs belonging to the same allocation class.

---

## Slabs

A slab contains blocks of a single size class, plus a metadata header. Slabs
are page-aligned and rounded to page-size boundaries.

```
+----------------+
| Slab metadata  |
+----------------+
| Block          |
+----------------+
| Block          |
+----------------+
| Block          |
+----------------+
```

---

## Block headers

Each allocated block carries the metadata required for constant-time recovery
during free. Layout (one header per allocator, all `alignas(8)`):

```
Block_header_small  (8 B) : is_in_tcache | n_block_in_slab | size_class_index | type
Block_header_medium (16 B): arena* | n_unit | size_class_index | is_in_tcache | type
Block_header_big    (8 B) : mmap_size | size_class_index | type
```

Headers are 8-byte aligned (not 16), and the `type` byte is always the last
byte of the header, i.e. the byte immediately before the user pointer.
`free(ptr)` therefore dispatches in O(1) with a single byte read
(`*((uint8_t*)ptr - 1)`) and recovers the full header from the known header
size. No global lookup is required.

---

## Small allocation path

The allocation strategy prioritizes locality and avoids unnecessary searching.

### 1. Virgin blocks

The first source of allocations is unused memory inside the current active
slab: the slab tracks a current position and a remaining capacity, and
allocation is a bump-pointer plus a decrement — O(1), sequential access, optimal
cache locality, no bitmap lookup.

### 2. Reusable free blocks

When no virgin blocks remain, previously freed blocks are reused. Free blocks
are tracked through partial slab arrays and bitmaps; the lookup finds the first
available block with `count_trailing_zeros` on the bitmap — O(1).

### 3. New slab allocation

If no available block exists, the search order implemented in `__malloc_small` is:

1. active slab (virgin blocks);
2. slab cache: partial slabs with free blocks, found through a two-level bitmap
   (`bitmap_array[8]` + `bitmap_global`, 512 entries) in O(1);
3. overflow `free_slab_list` (linked list used when the slab cache is full);
4. new slab carved from the active arena's free space;
5. new slab carved from a partial arena with free space (64-slot array + bitmask);
6. cross size-class borrow: scan `arena_has_free_space_bits` for the next larger
   class that has an arena with free space and carve a slab from it (the block is
   tagged with the borrowed class) instead of mapping new memory;
7. acquire a new arena: first from the arena reuse cache, otherwise `mmap`.

The goal is to maximize reuse before requesting additional memory.

---

## Free path

The free operation receives only a pointer. The allocator retrieves metadata
from the block header:

```
ptr -> Block Header -> Slab -> Arena
```

No global search is required. Expected complexity: **O(1)**.

---

## Slab cache and free slab list

Partial slabs produced by `free` are tracked so the allocation path can find
them in O(1):

* `Slab_cache_free_block`: a 512-entry array of `{slab*, arena*}` indexed by a
  two-level bitmap (`bitmap_array[8]` + `bitmap_global`); find-first-valid is a
  pair of `ctz` operations;
* when the cache is full, slabs overflow to a per-class singly linked
  `free_slab_list`.

A slab leaves the cache when its last free block is allocated. A `prefetch` of
the owning arena is issued when a cached slab is used, since the free path will
touch the arena metadata next.

---

## Arena reuse cache

An empty arena is not immediately `munmap`'d:

* small: `Arena_cache` (capacity 8) recycles whole 8 MB arenas;
* medium: `Arena_cache` (capacity 128) recycles span arenas.

Only when the cache is full does the allocator fall back to `munmap`.

---

## Arena removal

Arena deletion is not part of the fast path. When an arena becomes completely
unused, the allocator must remove slab references, update partial slab
structures and update arena caches. This operation can require traversal and is
therefore not O(1) — acceptable because it is rare. A retire/epoch scheme is
planned (see [roadmap.md](roadmap.md)).

---

## Medium allocator (16 KB – 512 KB)

Implemented as a unit-based span arena:

* each arena is 8 MB divided into fixed 32 KB allocation units (256 units);
* 24 size classes in 32 KB steps (32 KB – 768 KB); class `i` occupies exactly
  `i + 1` units;
* each arena owns a `Free_list`: a unit bitmap (`bitmap[4]` + `bitmap_global`)
  plus per-unit metadata (`has_metadata`, `distance`, `size_class_index`);
* allocation order: active arena free space → partial arena with free space →
  first-fit block (bitmap scan, splitting a larger free block and re-tagging the
  remainder) → new arena (reuse cache or `mmap`);
* free coalesces with the left and right neighbours when they are free; the
  `distance` field locates the head of a multi-unit free block without scanning.
  Merges that would exceed the maximum class are kept split.

Goals: reduce external fragmentation through coalescing, keep allocation at a
bitmap scan, avoid `mmap`/`munmap` churn via the arena cache.

---

## Big allocator (512 KB – 8 MB)

Implemented as per-class LIFO free lists backed by direct `mmap`:

* 8 size classes (768 KB – 8 MB);
* allocation pops from the class free list — the next pointer is stored inside
  the freed block payload — otherwise `mmap`s a new region tagged `BIG`;
* free pushes to the class free list; when a list reaches `MAX_BLOCKS = 2048`,
  the block is `munmap`'d instead, bounding retained memory.

Goal: avoid unnecessary `mmap`/`munmap` calls while limiting fragmentation.

---

## Huge allocations (> 8 MB)

Handled directly through `mmap()` / `munmap()`, avoiding keeping large unused
regions inside the allocator.

---

## Current parameters

| Parameter                  | Value                                        |
|----------------------------|----------------------------------------------|
| Arena size (global small)  | 8 MB                                         |
| Arena size (tcache small)  | 256 KB                                       |
| Arena size (medium)        | 8 MB                                         |
| Small allocation limit     | 16 KB                                        |
| Medium allocation limit    | 512 KB                                       |
| Big allocation limit       | 8 MB                                         |
| Medium allocation unit     | 32 KB                                        |
| Slab capacity              | 32–64 blocks (16 for tcache slabs)           |
| Block header size          | 8 B small / 16 B medium / 8 B big            |
| Block alignment            | 8 bytes (headers are `alignas(8)`)           |
| Small size classes         | 21 (~1.5x progression)                       |
| Medium size classes        | 24 (32 KB unit steps)                        |
| Big size classes           | 8                                            |
| Small allocator strategy   | Arena + Slab + Size Class + Tcache           |
| Free tracking (small)      | Slab bitmap + slab cache (512, 2-level bitmap) + free slab list |
| Free tracking (medium)     | Per-arena unit bitmap + coalescing           |
| Free tracking (big)        | LIFO free list per class (max 2048 blocks)   |
| Arena reuse                | Arena cache (8 global / 128 medium)          |

All parameters are subject to benchmark validation.

---

## Thread-local cache (Tcache)

MyAlloc has a two-level caching structure:

* global allocator state (`g_allocator`), shared by the process;
* thread-local cache (`thread_local Tcache g_tcache`), private to each thread.

Each `Tcache` contains:

* `Small_tcache`: independent per-class data (arenas, active slab, slab cache)
  with a 1 MB byte budget (`MAX_SIZE_TCACHE`);
* `Medium_tcache`: independent span-arena metadata with an 8 MB budget.

Key properties:

* tcache arenas are smaller (256 KB) than global arenas (8 MB) to keep
  thread-local working sets compact;
* every block header carries an `is_in_tcache` flag and `Arena::owner` records
  which tcache owns an arena;
* allocation tries the tcache first (`try_allocate_from_tcache`), then falls
  back to the global allocator;
* free routes back through `is_in_tcache` and `Arena::owner`.

Current limitations: the medium path does not yet consume `Medium_tcache` (the
struct exists but `__malloc_medium` ignores it), and freeing a block owned by
another thread's tcache is currently a silent no-op (see
[limitations.md](limitations.md)).

---

## Debug mode and guard pages

In `Debug` builds (`-DDEBUG_ALLOCATOR`) every arena mapping includes one extra
`PROT_NONE` guard page after the usable region: any overflow write faults
immediately. Internal `assert`s validate header type consistency on every free.
Build modes are defined in `CMakeLists.txt`:

* `Release`: `-O3 -g -fno-omit-frame-pointer` (VTune-friendly);
* `Debug`: `-O0 -g3 -DDEBUG_ALLOCATOR` (guard pages + assertions);
* `Bench`: `-O3` no symbols (maximum throughput).

---

## Complexity summary

| Operation            | Complexity |
|----------------------|------------|
| Allocation (fast)    | O(1)       |
| Free (fast)          | O(1)       |
| Arena removal        | O(n)       |

---

## Design philosophy

> Spend a small amount of metadata to remove expensive searches and keep the
> common allocation path simple.

The allocator prioritizes predictable performance, simple invariants, locality
and measurable improvements. Every optimization must be justified through
profiling and benchmarks.