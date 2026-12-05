# MyAlloc — Roadmap

This document describes the planned evolution of `myalloc`, in phases. The
single-threaded allocator with its benchmark suite is the current baseline;
the items below are the work in progress.

**Authorship.** The phases, the design principles and the acceptance criteria
below are the author's plan; the text was drafted and polished with AI
assistance (see the [README](../README.md#project-provenance-how-and-by-whom)).

---

## Current status

This branch is single-thread: the allocator serves one thread at a time and the
shared backend (`g_allocator`) has **no synchronization** — concurrent allocation
is undefined behavior. The `Tcache` structures exist (`src/internal/tcache.hpp`)
but the fast path does not consume them yet; wiring them in is the first step of
the multithreading work.

The goal of the multithreading work (separate branch) is:

> **bassissima latenza sul fast path (invariato) e latenza accettabile e
> prevedibile sul fallback** — very low latency on the fast path (unchanged),
> acceptable and predictable latency on the fallback.

---

## Phase 1 — Make the global fallback correct and safe

Scope: make the shared backend safe using size-class sharded locks, **without**
changing slab ownership semantics.

* The tcache fast path is wired in so the working set stays lock-free (Lever A/B
  below); the global path becomes the rare, slow path.
* The global path (`g_allocator`) becomes safe with **locks sharded per size
  class**: each class owns a `std::mutex` on its own cache line.
* Thread-exit reclamation is Phase 3.

Key design principles (non-negotiable rules for the phase):

1. **Never hold a syscall under a lock.** Arena acquisition does `mmap`
   (~µs): `mmap` happens *outside* the lock, then a short lock section links
   the arena. Same for `munmap` on arena removal.
2. **Never hold two class locks at once.** The current cross-class borrow mutates
   another class's arena list: the lock of class *i* must be released before
   acquiring the lock of class *j*. No nested locks → no deadlocks, no lock
   ordering constraints.
3. The cross-class bitmask (`arena_has_free_space_bits`) becomes atomic
   (`fetch_or` / `fetch_and`) and is *not* covered by the per-class lock.
4. False sharing: per-class locks on their own cache line; the atomic bitmask on
   its own line.
5. `std::mutex` (futex) as the default, not a spinlock: uncontended ~10–20 ns,
   contended = park without wasting CPU. A spin-bounded-then-yield variant only
   if profiling justifies it.

Two levers to keep the mutex cold:

* **Lever A — the tcache must absorb the working set.** The current cap
  (`MAX_SIZE_TCACHE = 1 MB` small) means, with a large per-thread working set,
  almost every allocation falls through to the global path → hot lock →
  serialization. Decision: raise/remove the cap so the per-thread lock-free path
  covers the working set, deferring reclamation to Phase 3.
* **Lever B — move the "active" state out of the shared struct.** `active_slab`
  / `active_arena` become a thread-local copy (a cache of "the slab I am carving
  from"), so that path does not take a lock. The lock remains only for the slab
  cache, the arena list and acquisition.

Structure → protection map:

| Shared structure                  | Phase 1 protection                          |
|-----------------------------------|---------------------------------------------|
| `Size_class_data` (small)         | 1 `std::mutex` per class, own cache line    |
| `active_slab` / `active_arena`    | thread-local copy (Lever B)                 |
| `arena_has_free_space_bits`       | `std::atomic<uint32_t>` CAS on bits         |
| `big::Free_list[8]`               | per-class mutex (Phase 1) → Treiber (1.5)   |
| `g_arena_cache`, `g_arena_cache_tcache` | dedicated small mutex                |
| medium `Span_arena_list_metadata` | 1 medium mutex (Phase 1) → per-arena shards |
| counters                          | `thread_local` (never under a lock)         |

Known hazards to mark (do not block Phase 1):

* Arena removal with `live_slabs == 0` scans `entries[512]` + `free_slab_list`
  to purge references → O(512) scan under lock = latency spike. Acceptable in
  Phase 1 (rare path); retire/epoch is Phase 2/3.
* ABA risk if `big::Free_list` becomes a Treiber stack: tagged 128-bit CAS
  (`cmpxchg16b`) with a version counter. Phase 1 uses a mutex, so no ABA.

### Phase 1 acceptance criteria

1. `bench_mt --threads 16 --working-set-mb 100 --runs 10` must not crash;
2. `test_correctness` stays green (single-thread unchanged);
3. `bench_mt --threads 1` does not regress vs today (the mutex must not appear
   in a single-thread profile);
4. `bench_mt --threads 16` myalloc ≥ glibc;
5. no lock in the VTune profile of the tcache fast path.

---

## Phase 2 — Cross-thread handoff (xblock)

* **xblock for slabs**: lock-free cross-thread handoff so a block allocated by
  thread A and freed by thread B is reclaimed instead of leaked.
* **Free cross-thread of tcache blocks**: today a silent no-op (leak).
* Optional upgrade of the big free list to a lock-free Treiber stack (see Phase 1
  hazards above for ABA mitigation).

---

## Phase 3 — Thread-exit and arena lifecycle

* **TLS destructor / arena adoption at thread exit**: the `thread_local` tcache
  must return its arenas to the global pool when the thread exits (today they
  would be stranded).
* **Retire/epoch for arena removal** to eliminate the O(512) scanning purge.

---

## Phase 4 — NUMA awareness

Basic NUMA benefit is already free: `mmap(MAP_ANONYMOUS)` + first-touch places
an arena's pages on the node of the thread that touches them → thread-arena
layout is node-local without effort.

Seams to add later (default = current single-node behavior):

* shard the global pool per NUMA node (`sched_getcpu()` → node);
* node-preferring borrow/acquisition in the cross-class path, to avoid dragging
  remote pages;
* full NUMA-aware slab caches (per-node cache) — not designed yet.

---

## Explicitly out of these phases

* Public `malloc`/`free` interposition (currently `calloc`/`realloc` are
  unimplemented and the symbol overrides are commented out);
* `mmap` superchunk arena batching (declared, not wired);
* drop-in `LD_PRELOAD` replacement of the system allocator.

---

## See also

* [design.md](design.md) — architecture and current implementation;
* [limitations.md](limitations.md) — known current limitations;
* [benchmarks.md](benchmarks.md) — benchmark methodology and results.