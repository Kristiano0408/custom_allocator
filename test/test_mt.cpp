// =====================================================================
// Multithread benchmark: myalloc vs glibc malloc
//
// Default workload (override via CLI):
//   - 16 threads
//   - each thread keeps a ~100 MB live working set
//   - 10 runs, median reported
//
// Per-thread pattern:
//   1. FILL   : allocate N random blocks until the live working set
//               reaches ~100 MB (N derived from the mean block size).
//   2. CHURN  : repeatedly free one random live slot and allocate a new
//               random block into it. One free + one alloc per step keeps
//               the live count constant at N, so the working set hovers
//               around 100 MB while maximally stressing the reuse paths.
//   3. DRAIN  : free everything.
//
// Determinism: each thread uses a fixed seed derived only from its id,
// identical for both allocators, so myalloc and glibc replay EXACTLY the
// same sequence of sizes and free-slot indices. The allocator itself
// never touches the RNG.
//
// NOTE ON THREAD SAFETY: the current myalloc global backend (g_allocator)
// has NO synchronization. Running myalloc across 16 threads is undefined
// behavior until the multithread version (per-thread tcache + sharded
// fallback + per-slab cross-thread handoff) is implemented. The glibc
// phase is always safe and gives the baseline to beat. myalloc is run
// AFTER glibc so its numbers are already printed even if myalloc crashes.
// =====================================================================

#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#include <random>
#include <algorithm>
#include <string>

#include "../src/internal/myalloc_internal.hpp"

// ---------------------------------------------------------------------
// Timing helpers (same style as test.cpp)
// ---------------------------------------------------------------------
using Clock = std::chrono::high_resolution_clock;

static double ms_since(Clock::time_point s, Clock::time_point e)
{
    return std::chrono::duration<double, std::milli>(e - s).count();
}

static double median_of(std::vector<double> v)
{
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// ---------------------------------------------------------------------
// Allocator indirection
// ---------------------------------------------------------------------
using AllocFn = void* (*)(size_t);
using FreeFn  = void  (*)(void*);

static void* glibc_alloc(size_t s) { return std::malloc(s); }
static void  glibc_free (void* p)  { std::free(p); }
static void* my_alloc   (size_t s) { return __malloc(s); }
static void  my_free    (void* p)  { __free(p); }

// ---------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------
struct Config
{
    size_t   threads            = 16;
    size_t   working_set_bytes  = 100ull * 1024ull * 1024ull; // 100 MB / thread
    int      runs               = 10;
    size_t   size_min           = 8;
    size_t   size_max           = 4096;
    bool     touch              = false; // memset each block (forces page faults)
    bool     run_glibc          = true;
    bool     run_myalloc        = true;
    uint64_t base_seed          = 0xC0FFEEull;
};

// ---------------------------------------------------------------------
// One thread's full FILL -> CHURN -> DRAIN cycle
// ---------------------------------------------------------------------
static void worker(AllocFn alloc, FreeFn free_fn,
                   size_t N, size_t churn_iters,
                   size_t size_min, size_t size_max,
                   uint64_t seed, bool touch)
{
    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<size_t> size_dist(size_min, size_max);
    std::uniform_int_distribution<size_t> slot_dist(0, N - 1);

    std::vector<void*> live(N, nullptr);

    // 1. FILL
    for (size_t i = 0; i < N; ++i)
    {
        size_t s = size_dist(rng);
        void* p = alloc(s);
        if (touch && p) std::memset(p, 0, s);
        live[i] = p;
    }

    // 2. CHURN (one free + one alloc per step -> live count stays N)
    for (size_t it = 0; it < churn_iters; ++it)
    {
        size_t idx = slot_dist(rng);
        free_fn(live[idx]);
        size_t s = size_dist(rng);
        void* p = alloc(s);
        if (touch && p) std::memset(p, 0, s);
        live[idx] = p;
    }

    // 3. DRAIN
    for (size_t i = 0; i < N; ++i) free_fn(live[i]);
}

// ---------------------------------------------------------------------
// One parallel run of a whole phase (all threads), returns wall-clock ms
// ---------------------------------------------------------------------
static double run_phase(AllocFn alloc, FreeFn free_fn, const Config& cfg,
                        size_t& out_N, size_t& out_churn)
{
    size_t mean = (cfg.size_min + cfg.size_max) / 2;
    if (mean < 1) mean = 1;
    size_t N = cfg.working_set_bytes / mean;   // blocks to reach ~working set
    if (N < 1) N = 1;
    size_t churn = 4 * N;                      // 4 churn cycles per thread
    out_N = N; out_churn = churn;

    std::vector<std::thread> th;
    th.reserve(cfg.threads);

    auto start = Clock::now();
    for (size_t t = 0; t < cfg.threads; ++t)
    {
        // Seed depends ONLY on thread id -> identical sequence for both
        // allocators, and identical work for every run (stable median).
        uint64_t seed = cfg.base_seed + static_cast<uint64_t>(t) * 7919ull;
        th.emplace_back(worker, alloc, free_fn, N, churn,
                        cfg.size_min, cfg.size_max, seed, cfg.touch);
    }
    for (auto& x : th) x.join();
    auto end = Clock::now();

    return ms_since(start, end);
}

// ---------------------------------------------------------------------
// Run all repetitions for one allocator, print per-run + median
// ---------------------------------------------------------------------
static double run_allocator(const char* name, AllocFn alloc, FreeFn free_fn,
                            const Config& cfg)
{
    std::vector<double> times;
    times.reserve(cfg.runs);
    size_t N = 0, churn = 0;

    for (int r = 0; r < cfg.runs; ++r)
    {
        double ms = run_phase(alloc, free_fn, cfg, N, churn);
        times.push_back(ms);
        printf("  %-8s run %2d : %10.3f ms\n", name, r + 1, ms);
    }

    double med = median_of(times);
    auto mm = std::minmax_element(times.begin(), times.end());

    // total allocator operations per run = threads * (fill N + churn + drain N)
    double total_ops = static_cast<double>(cfg.threads) *
                       (static_cast<double>(N) * 2.0 + static_cast<double>(churn));
    double mops = (total_ops / 1e6) / (med / 1000.0); // Mops/s at median

    printf("  %-8s MEDIAN   : %10.3f ms   (min %.3f / max %.3f)\n",
           name, med, *mm.first, *mm.second);
    printf("  %-8s throughput: %10.3f Mops/s  (N=%zu/thread, churn=%zu/thread)\n\n",
           name, mops, N, churn);
    fflush(stdout);

    return med;
}

// ---------------------------------------------------------------------
// CLI parsing
// ---------------------------------------------------------------------
static Config parse_args(int argc, char** argv)
{
    Config cfg;
    for (int i = 1; i < argc; ++i)
    {
        std::string a = argv[i];
        auto next = [&](void) -> size_t {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", a.c_str()); std::exit(2); }
            return std::strtoull(argv[++i], nullptr, 10);
        };
        if      (a == "--threads")     cfg.threads = next();
        else if (a == "--working-set-mb") cfg.working_set_bytes = next() * 1024ull * 1024ull;
        else if (a == "--runs")        cfg.runs = static_cast<int>(next());
        else if (a == "--size-min")    cfg.size_min = next();
        else if (a == "--size-max")    cfg.size_max = next();
        else if (a == "--touch")       cfg.touch = true;
        else if (a == "--glibc-only")  { cfg.run_glibc = true;  cfg.run_myalloc = false; }
        else if (a == "--myalloc-only"){ cfg.run_glibc = false; cfg.run_myalloc = true;  }
        else if (a == "--seed")        cfg.base_seed = next();
        else if (a == "--help")
        {
            printf("usage: bench_mt [--threads N] [--working-set-mb MB] [--runs R]\n"
                   "                [--size-min S] [--size-max S] [--touch]\n"
                   "                [--glibc-only | --myalloc-only] [--seed S]\n");
            std::exit(0);
        }
        else { std::fprintf(stderr, "unknown arg: %s\n", a.c_str()); std::exit(2); }
    }
    return cfg;
}

int main(int argc, char** argv)
{
    Config cfg = parse_args(argc, argv);

    printf("\n=====================================================\n");
    printf(" Multithread benchmark: myalloc vs glibc malloc\n");
    printf("=====================================================\n");
    printf("  threads        : %zu\n", cfg.threads);
    printf("  working set    : %llu MB / thread\n",
           (unsigned long long)(cfg.working_set_bytes / (1024ull * 1024ull)));
    printf("  runs           : %d (median reported)\n", cfg.runs);
    printf("  size range     : [%zu, %zu] B\n", cfg.size_min, cfg.size_max);
    printf("  touch (memset) : %s\n", cfg.touch ? "yes" : "no");
    printf("=====================================================\n\n");

    double med_glibc = 0.0, med_my = 0.0;

    // glibc FIRST: always safe, and its numbers survive even if myalloc crashes.
    if (cfg.run_glibc)
        med_glibc = run_allocator("glibc", glibc_alloc, glibc_free, cfg);

    if (cfg.run_myalloc)
    {
        printf("  [!] myalloc global backend is NOT yet thread-safe:\n");
        printf("      running it across %zu threads is undefined behavior\n", cfg.threads);
        printf("      until the multithread version lands. Expect crashes\n");
        printf("      or invalid numbers here; this run is a smoke test.\n\n");
        fflush(stdout);
        med_my = run_allocator("myalloc", my_alloc, my_free, cfg);
    }

    if (cfg.run_glibc && cfg.run_myalloc)
    {
        printf("=====================================================\n");
        printf("  glibc median : %10.3f ms\n", med_glibc);
        printf("  myalloc median: %10.3f ms\n", med_my);
        printf("  ratio (my/glibc): %10.3f\n", med_my / med_glibc);
        printf("=====================================================\n");
    }

    return 0;
}
