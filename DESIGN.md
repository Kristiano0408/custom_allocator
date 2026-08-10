# MyAlloc Design Document

## Overview

MyAlloc is a custom general-purpose memory allocator designed to be a performant and production-oriented alternative to the standard `malloc` implementation.

The main objective is not only raw allocation speed, but a complete allocator architecture focused on:

* low latency allocation/free paths;
* predictable complexity;
* reduced fragmentation;
* high memory locality;
* efficient reuse of already allocated memory.

The initial optimization target is the small allocation range, where real-world workloads usually generate a large number of allocations.

The primary focus is:

```
0 - 16 KB
```

The remaining allocation ranges will use different strategies optimized through benchmarks.

---

# Architecture Overview

MyAlloc is divided into multiple allocators depending on requested allocation size.

```
malloc(size)

        |
        |
        +----------------+
        |                |
        v                v

 Small allocator    Medium allocator
   <=16 KB          16 KB - ~512 KB


        |
        v

 Large allocator
  ~512 KB - MB


        |
        v

 Huge allocations
 mmap / munmap
```

The thresholds are configurable and will be validated through performance analysis.

---

# Small Allocator

## Goal

The small allocator is designed for allocations up to 16 KB.

The main goals are:

* O(1) allocation;
* O(1) free;
* minimal fragmentation;
* cache-friendly memory layout.

The design uses:

* arenas;
* slabs;
* size classes;
* block metadata.

---

# Arena Design

Small allocations are managed inside arenas obtained from the operating system.

Current arena size:

```
8 MB
```

Reasons:

* amortize mmap overhead;
* reduce kernel interactions;
* improve locality;
* contain multiple slabs.

The final size will be determined through benchmarks.

An arena contains slabs belonging to the same allocation class.

---

# Slab Design

A slab contains blocks of a single size class.

Example:

```
Arena(64)

+----------------+
| Slab 64 bytes  |
+----------------+
| Slab 64 bytes  |
+----------------+
| Slab 64 bytes |
+----------------+
```

Each slab contains:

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

The slab layout is calculated so that metadata and blocks respect required alignment constraints.

Slabs are page-aligned and rounded to page size boundaries.

---

# Block Design

Each allocated block contains metadata required for constant-time recovery during free.

Layout:

```
+----------------+
| Block Header   |
+----------------+
| User Payload   |
+----------------+
```

The block header contains information such as:

* slab identification;
* allocator/class information;
* metadata required to route free operations.

The block header is aligned to 16 bytes to guarantee correct alignment for returned pointers.

---

# Small Allocation Path

The allocation strategy prioritizes locality and avoids unnecessary searching.

The allocation order is:

## 1. Virgin blocks

The first source of allocations is unused memory inside the current active slab.

The slab maintains:

* current allocation position;
* remaining capacity.

Example:

```
current -> next unused block
remaining -> number of unused blocks
```

Allocation:

```
block = current

current += block_size
remaining--
```

Complexity:

```
O(1)
```

Advantages:

* sequential memory access;
* optimal cache locality;
* no bitmap lookup.

---

## 2. Reusable free blocks

When no virgin blocks remain, previously freed blocks are reused.

Free blocks are tracked through:

* partial slab arrays;
* bitmap of available blocks.

The bitmap lookup uses bit operations:

```
bitmap
   |
   v
count trailing zeros
   |
   v
free block index
```

Complexity:

```
O(1)
```

---

## 3. New slab allocation

If no available block exists:

Search order:

1. active slab;
2. partial slabs in current arena;
3. partial slabs in other arenas of the same size class;
4. slabs with unused virgin blocks;
5. create new slab;
6. create new arena.

The goal is to maximize reuse before requesting additional memory.

---

# Free Path

The free operation receives only a pointer:

```
free(ptr)
```

The allocator retrieves metadata from the block header.

Path:

```
ptr

 |

Block Header

 |

Slab

 |

Arena
```

No global search is required.

Expected complexity:

```
O(1)
```

---

# Arena Removal

Arena deletion is not part of the fast path.

When an arena becomes completely unused, the allocator must:

* remove slab references;
* update partial slab structures;
* update arena caches.

This operation can require traversal and is therefore not O(1).

This is acceptable because it is a rare operation.

---

# Medium Allocator

Range:

```
16 KB - ~512 KB
```

The exact threshold will be decided through benchmarks.

The medium allocator will use larger regions containing blocks of different sizes.

Goals:

* reduce external fragmentation;
* maintain good allocation speed;
* avoid excessive mmap calls.

Possible strategies:

* segregated free lists;
* size buckets;
* coalescing.

---

# Large Allocator

Range:

```
~512 KB - several MB
```

Large allocations use mmap-backed regions.

The allocator maintains reusable memory through:

* free lists;
* size classes for common large allocations.

Goal:

avoid unnecessary mmap/munmap calls while limiting fragmentation.

---

# Huge Allocations

Very large allocations are directly handled through:

```
mmap()
```

and returned with:

```
munmap()
```

This avoids keeping large unused memory regions inside the allocator.

---

# Complexity Goals

Fast allocation path:

```
O(1)
```

Fast free path:

```
O(1)
```

Arena deletion:

```
O(n)
```

where n depends on internal structures that must be updated.

---

# Current Parameters

Current design parameters:

| Parameter                | Value                     |
| ------------------------ | ------------------------- |
| Arena size               | 8 MB                      |
| Small allocation limit   | 16 KB                     |
| Slab capacity            | 32 blocks                 |
| Block alignment          | 16 bytes                  |
| Small allocator strategy | Arena + Slab + Size Class |
| Free tracking            | Bitmap                    |

All parameters are subject to benchmark validation.

---

# Benchmark-driven Development

All architectural decisions must be validated experimentally.

Important metrics:

* allocation latency;
* free latency;
* throughput;
* cache misses;
* branch misses;
* memory overhead;
* fragmentation;
* number of arenas created.

The allocator should not optimize theoretical cases at the expense of real workloads.

---

# Design Philosophy

The main design principle is:

> Spend a small amount of metadata to remove expensive searches and keep the common allocation path simple.

The allocator prioritizes:

* predictable performance;
* simple invariants;
* locality;
* measurable improvements.

Every optimization must be justified through profiling and benchmarks.
