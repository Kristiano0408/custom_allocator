# MyAlloc — Limitations

Honest list of what `myalloc` does **not** do today. This project is a portfolio
piece focused on the single-threaded fast path; the items below are documented
as known limitations, some of which are addressed in the
[roadmap](roadmap.md).

---

## Threading

* **The shared backend is not thread-safe.** The tcache is `thread_local`
  (fast path is per-thread and lock-free), but the global allocator
  (`g_allocator`) has no synchronization. Concurrent allocation that falls
  through to the global path is **undefined behavior**.
* **Freeing a block owned by another thread's tcache is a silent no-op**
  (the block is leaked, never reclaimed). A real cross-thread handoff (xblock)
  is planned in Phase 2 of the [roadmap](roadmap.md).
* **No thread-exit reclamation**: tcache arenas stranded by a thread that exits
  are not returned to the global pool (Phase 3).

## Memory management

* **No `free_block` for cross-thread tcache blocks** — see above.
* **Medium tcache is defined but unused**: `Medium_tcache` exists, but
  `__malloc_medium` ignores it and `is_in_tcache` on medium headers is never set.
* **Arena removal is O(n)**: when an arena becomes completely unused, the
  allocator must purge references and update partial slab structures; this is a
  rare operation, not O(1).
* **First-touch page faults dominate the profile**: freshly mapped arena pages
  are faulted in one by one on first write (~67% of samples in `perf`).
  Candidate mitigations: `MAP_POPULATE`, wider THP coverage, arena reuse
  (partially mitigated by the arena cache), slab pre-touching.
* **Parameters not validated against benchmarks**: the thresholds (16 KB /
  512 KB / 8 MB) and arena sizes are the current design, not yet tuned by
  experiment.

## Public API

* **`malloc`/`free` interposition is not active.** The declarations in
  `include/myalloc.h` (and `api.cpp`) are commented out; the allocator is used
  from C++ through `src/internal/myalloc_internal.hpp` (`__malloc` / `__free`).
* **`calloc` and `realloc` are unimplemented** (they return `nullptr`).
* **Not a drop-in allocator**: to ship as a replacement it would need the
  export/attribute plumbing (already prepared in `myalloc_attributes.h`) plus
  the implemented `calloc`/`realloc` and symbol overrides.

## Other known issues

* `madvise(MADV_HUGEPAGE)` in the global small path is called with
  `ARENA_SIZE_TCACHE` (256 KB) on an 8 MB arena — likely a copy-paste bug; only
  the first 256 KB is advised. The tcache path is correct.
* `Slab::free_block_bitmap` defaults to `1` in the struct but slabs are
  initialized to `0` in `create_slab_in_arena_and_setup`; the default is
  misleading (correctness hazard, not threading).
* `Arena_superchunk` (32 arenas per single `mmap`) is declared but not
  implemented.
* Medium TODO (tracked in the local `cose_da_fare.txt`): global bitmap per unit
  and per-arena free-block bitmap arrays.

---

These limitations are part of the project's learning value: they are documented
here deliberately, with the corresponding phases of the
[roadmap](roadmap.md) for each fix.