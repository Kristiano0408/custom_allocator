# MyAlloc — Limitations

Honest list of what `myalloc` does **not** do today. This project is a portfolio
piece focused on the single-threaded fast path; the items below are documented
as known limitations, some of which are addressed in the
[roadmap](roadmap.md).

**Authorship.** The limitations and known issues are the author's findings; this
document was drafted and polished with AI assistance (see the
[README](../README.md#project-provenance-how-and-by-whom)).

---

## Threading

* **The allocator is single-thread only on this branch.** The tcache structures
  exist but the fast path does not consume them yet, and the global allocator
  (`g_allocator`) has no synchronization. Concurrent allocation is **undefined
  behavior**. The multithreaded work (locked/sharded fallback, cross-thread
  handoff) is planned in the [roadmap](roadmap.md).
* **No thread-exit reclamation** planned yet beyond the roadmap phases.

## Memory management

* **Tcache fast path not wired**: the `Tcache` structures exist and are passed
  to `__malloc`/`__free`, but the allocation path does not consume them yet
  (work in progress on the multithreading branch).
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
  the first 256 KB is advised.
* `Slab::free_block_bitmap` defaults to `1` in the struct but slabs are
  initialized to `0` in `create_slab_in_arena_and_setup`; the default is
  misleading (correctness hazard, not threading).
* `Arena_superchunk` (32 arenas per single `mmap`) is declared but not
  implemented.

---

These limitations are part of the project's learning value: they are documented
here deliberately, with the corresponding phases of the
[roadmap](roadmap.md) for each fix.