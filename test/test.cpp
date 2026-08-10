#include <chrono>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <random>
#include <algorithm>
#include <numeric>
#include <cstring>
#include <sys/resource.h>

// =====================================================================
// Scelta allocator
// =====================================================================
// - Nessun flag          → confronta myalloc vs malloc (comportamento attuale)
// -DUSE_MYALLOC_ONLY     → usa SOLO il tuo allocator
// -DUSE_GLIBC_MALLOC     → usa SOLO malloc/free di glibc
// =====================================================================

#if defined(USE_GLIBC_MALLOC)
    // Solo glibc – non includere i tuoi header
    #include <cstdlib>
    #include "../src/internal/malloc_small_helpers.hpp" // per statistiche interne (solo per stampa, non per allocazione)
    #define MY_MALLOC(sz)   std::malloc(sz)
    #define MY_FREE(p)      std::free(p)
    #define LIB_MALLOC(sz)  std::malloc(sz)
    #define LIB_FREE(p)     std::free(p)
#elif defined(USE_MYALLOC_ONLY)
    #include "../src/internal/myalloc_internal.hpp"
    #include "../src/internal/malloc_small_helpers.hpp"
    #define MY_MALLOC(sz)   __malloc(sz)
    #define MY_FREE(p)      __free(p)
    #define LIB_MALLOC(sz)  __malloc(sz)   // stesso, così i benchmark "lib" diventano no-op di confronto
    #define LIB_FREE(p)     __free(p)
#else
    // Modalità confronto
    #include "../src/internal/myalloc_internal.hpp"
    #include "../src/internal/malloc_small_helpers.hpp"
    #include <cstdlib>
    #define MY_MALLOC(sz)   __malloc(sz)
    #define MY_FREE(p)      __free(p)
    #define LIB_MALLOC(sz)  std::malloc(sz)
    #define LIB_FREE(p)     std::free(p)
#endif

// =====================================================================
// Utility (invariate)
// =====================================================================

using Clock = std::chrono::high_resolution_clock;

static double ms_since(Clock::time_point start, Clock::time_point end)
{
    return std::chrono::duration<double, std::milli>(end - start).count();
}

static double median_of(std::vector<double> v)
{
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

struct Stats
{
    double median, min, max;
};

static Stats stats_of(const std::vector<double>& v)
{
    Stats s;
    s.median = median_of(v);
    auto mm = std::minmax_element(v.begin(), v.end());
    s.min = *mm.first;
    s.max = *mm.second;
    return s;
}

static void print_rusage_delta(const char* name, const rusage& before, const rusage& after)
{
    printf("%s\n", name);
    printf("  Max RSS            : %ld KB\n", after.ru_maxrss - before.ru_maxrss);
    printf("  Minor page faults  : %ld\n", after.ru_minflt - before.ru_minflt);
    printf("  Major page faults  : %ld\n", after.ru_majflt - before.ru_majflt);
    printf("  Voluntary ctx sw   : %ld\n", after.ru_nvcsw - before.ru_nvcsw);
    printf("  Involuntary ctx sw : %ld\n", after.ru_nivcsw - before.ru_nivcsw);
}

// ... (SWEEP_SIZES, n_for_size, n_for_touch_budget, print_sweep_header, print_sweep_row restano uguali)
// -----------------------------------------------------------------------
// Range di size condiviso da TUTTI i benchmark parametrizzati. Fitto a
// cavallo della soglia mmap (assumendo MEMORY_THRESHOLD == 524288 come
// nel sorgente visto finora — aggiorna qui se la cambi nel tuo allocator).
// -----------------------------------------------------------------------

static const size_t SWEEP_SIZES[] =
{
    8, 16, 32, 64, 128, 256, 512,               // small (slab)
    1024, 2048, 4096, 8192,                      // medium-small (slab)
    16384, 32768, 65536, 131072, 262144,         // medium-large (slab)
    393216, 458752, 524287,                      // a ridosso della soglia (ancora slab)
    524288, 655360, 786432, 1048576,             // sulla soglia / appena sopra (mmap diretto)
    2097152, 4194304                              // grande, mmap puro
};

// Quante ripetizioni di ogni size per la mediana. Piu' alto = piu'
// pulito ma piu' lento; con size grandi il tempo per singolo run
// cresce parecchio quindi teniamolo basso di default.
static constexpr int SWEEP_RUNS = 5;

// n scala all'indietro al crescere della size, altrimenti i benchmark
// sulle size grandi durano ore e saturano la RAM. La soglia e il
// fattore sono empirici: aggiustali se la tua macchina ha piu'/meno
// RAM o se vuoi run piu' rapidi/piu' precisi.
static size_t n_for_size(size_t base_n, size_t size)
{
    if (size >= 1024 * 1024) return std::max<size_t>(50, base_n / 500);
    if (size >= 65536)       return std::max<size_t>(200, base_n / 50);
    if (size >= 4096)        return std::max<size_t>(1000, base_n / 10);
    return base_n;
}

// Stessa idea ma per benchmark che oltre ad allocare TOCCANO ogni byte
// (costo O(n*size), non solo O(n)) — qui la size pesa molto di piu'
// quindi il budget e' espresso in byte totali processati, non in n.
static size_t n_for_touch_budget(size_t total_bytes_budget, size_t size)
{
    return std::max<size_t>(10, total_bytes_budget / size);
}

static void print_sweep_header(const char* title)
{
    printf("\n=====================================================\n");
    printf(" %s\n", title);
    printf("=====================================================\n");
    printf("%12s %10s %5s | %10s %10s %10s | %10s %10s %10s | %8s\n",
           "size(B)", "n", "runs", "myalloc", "min", "max", "malloc", "min", "max", "ratio");
}

static void print_sweep_row(size_t size, size_t n, int runs, const Stats& sm, const Stats& sl)
{
    printf("%12zu %10zu %5d | %10.3f %10.3f %10.3f | %10.3f %10.3f %10.3f | %8.3f\n",
           size, n, runs,
           sm.median, sm.min, sm.max,
           sl.median, sl.min, sl.max,
           sm.median / sl.median);
}

// =====================================================================
// Benchmark: sequential alloc/free, size fissa
// =====================================================================

static double bench_sequential_myalloc(size_t n, size_t alloc_size)
{
    std::vector<void*> ptrs(n);
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++) ptrs[i] = MY_MALLOC(alloc_size);
    for (size_t i = 0; i < n; i++) MY_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

static double bench_sequential_malloc(size_t n, size_t alloc_size)
{
    std::vector<void*> ptrs(n);
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++) ptrs[i] = LIB_MALLOC(alloc_size);
    for (size_t i = 0; i < n; i++) LIB_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

// =====================================================================
// Benchmark: random sizes, alloc poi free (copre l'intero range in
// un'unica run, di proposito — e' un test diverso dagli "sweep per
// size fissa": qui il mix stesso di size e' il punto del test)
//
// IMPORTANTE: la sequenza di size viene generata UNA VOLTA da fuori e
// passata identica a entrambi gli allocator. Non passiamo mai un
// std::mt19937& direttamente ai bench: se lo si fa, la seconda chiamata
// consuma lo stream da dove l'ha lasciato la prima, e i due allocator
// finiscono per vedere sequenze diverse pur "stessa distribuzione".
// =====================================================================

static double bench_random_myalloc(const std::vector<size_t>& sizes)
{
    std::vector<void*> ptrs(sizes.size());
    auto start = Clock::now();
    for (size_t i = 0; i < sizes.size(); i++) ptrs[i] = MY_MALLOC(sizes[i]);
    for (size_t i = 0; i < sizes.size(); i++) MY_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

static double bench_random_malloc(const std::vector<size_t>& sizes)
{
    std::vector<void*> ptrs(sizes.size());
    auto start = Clock::now();
    for (size_t i = 0; i < sizes.size(); i++) ptrs[i] = LIB_MALLOC(sizes[i]);
    for (size_t i = 0; i < sizes.size(); i++) LIB_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

// =====================================================================
// Benchmark: interleaved alloc/free (pattern non FIFO/LIFO), ora
// parametrizzato per size — cosi' vediamo se il pattern "non pulito"
// di alloc/free si comporta diversamente a seconda della classe.
// Deterministico di suo (nessun rng), va bene com'era per la logica.
// =====================================================================

static double bench_interleaved_myalloc(size_t n, size_t size)
{
    std::vector<void*> ptrs;
    ptrs.reserve(n);
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++)
    {
        ptrs.push_back(MY_MALLOC(size));
        if (ptrs.size() > 10 && i % 3 == 0)
        {
            MY_FREE(ptrs[ptrs.size() - 5]);
            ptrs[ptrs.size() - 5] = nullptr;
        }
    }
    for (void* p : ptrs) if (p) MY_FREE(p);
    auto end = Clock::now();
    return ms_since(start, end);
}

static double bench_interleaved_malloc(size_t n, size_t size)
{
    std::vector<void*> ptrs;
    ptrs.reserve(n);
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++)
    {
        ptrs.push_back(LIB_MALLOC(size));
        if (ptrs.size() > 10 && i % 3 == 0)
        {
            LIB_FREE(ptrs[ptrs.size() - 5]);
            ptrs[ptrs.size() - 5] = nullptr;
        }
    }
    for (void* p : ptrs) if (p) LIB_FREE(p);
    auto end = Clock::now();
    return ms_since(start, end);
}

// =====================================================================
// Benchmark: random free order
//
// Stessa logica del bench random sizes: sia le size sia l'ORDINE di
// free sono generati una volta sola e riusati identici per entrambi
// gli allocator (altrimenti myalloc potrebbe beccare un ordine di free
// "fortunato" per il riuso di slab caldi mentre malloc no, o viceversa).
// =====================================================================

static double bench_random_free_myalloc(const std::vector<size_t>& sizes, const std::vector<size_t>& free_order)
{
    size_t n = sizes.size();
    std::vector<void*> ptrs(n);
    for (size_t i = 0; i < n; i++) ptrs[i] = MY_MALLOC(sizes[i]);

    auto start = Clock::now();
    for (size_t idx : free_order) MY_FREE(ptrs[idx]);
    auto end = Clock::now();
    return ms_since(start, end);
}

static double bench_random_free_malloc(const std::vector<size_t>& sizes, const std::vector<size_t>& free_order)
{
    size_t n = sizes.size();
    std::vector<void*> ptrs(n);
    for (size_t i = 0; i < n; i++) ptrs[i] = LIB_MALLOC(sizes[i]);

    auto start = Clock::now();
    for (size_t idx : free_order) LIB_FREE(ptrs[idx]);
    auto end = Clock::now();
    return ms_since(start, end);
}

// =====================================================================
// Benchmark: reuse (stessa size, secondo giro dopo aver liberato tutto)
// parametrizzato per size.
// =====================================================================

static double bench_reuse_myalloc(size_t n, size_t size)
{
    std::vector<void*> ptrs(n);
    for (size_t i = 0; i < n; i++) ptrs[i] = MY_MALLOC(size);
    for (size_t i = 0; i < n; i++) MY_FREE(ptrs[i]);

    auto start = Clock::now();
    for (size_t i = 0; i < n; i++) ptrs[i] = MY_MALLOC(size);
    for (size_t i = 0; i < n; i++) MY_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

static double bench_reuse_malloc(size_t n, size_t size)
{
    std::vector<void*> ptrs(n);
    for (size_t i = 0; i < n; i++) ptrs[i] = LIB_MALLOC(size);
    for (size_t i = 0; i < n; i++) LIB_FREE(ptrs[i]);

    auto start = Clock::now();
    for (size_t i = 0; i < n; i++) ptrs[i] = LIB_MALLOC(size);
    for (size_t i = 0; i < n; i++) LIB_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

// =====================================================================
// Benchmark: touch (page fault reale, tocchiamo la memoria con memset)
// =====================================================================

static double bench_touch_myalloc(size_t n, size_t size)
{
    std::vector<void*> ptrs(n);
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++)
    {
        ptrs[i] = MY_MALLOC(size);
        memset(ptrs[i], 0, size);
    }
    for (size_t i = 0; i < n; i++) MY_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

static double bench_touch_malloc(size_t n, size_t size)
{
    std::vector<void*> ptrs(n);
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++)
    {
        ptrs[i] = LIB_MALLOC(size);
        memset(ptrs[i], 0, size);
    }
    for (size_t i = 0; i < n; i++) LIB_FREE(ptrs[i]);
    auto end = Clock::now();
    return ms_since(start, end);
}

// =====================================================================
// Benchmark: cache locality (somma sequenziale byte per byte)
// =====================================================================

static double bench_read_myalloc(size_t n, size_t size)
{
    std::vector<char*> ptrs(n);
    for (size_t i = 0; i < n; i++)
    {
        ptrs[i] = (char*)MY_MALLOC(size);
        memset(ptrs[i], 1, size);
    }

    volatile uint64_t sum = 0;
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++)
        for (size_t j = 0; j < size; j++)
            sum += ptrs[i][j];
    auto end = Clock::now();

    for (size_t i = 0; i < n; i++) MY_FREE(ptrs[i]);
    return ms_since(start, end);
}

static double bench_read_malloc(size_t n, size_t size)
{
    std::vector<char*> ptrs(n);
    for (size_t i = 0; i < n; i++)
    {
        ptrs[i] = (char*)LIB_MALLOC(size);
        memset(ptrs[i], 1, size);
    }

    volatile uint64_t sum = 0;
    auto start = Clock::now();
    for (size_t i = 0; i < n; i++)
        for (size_t j = 0; j < size; j++)
            sum += ptrs[i][j];
    auto end = Clock::now();

    for (size_t i = 0; i < n; i++) LIB_FREE(ptrs[i]);
    return ms_since(start, end);
}

// =====================================================================
// Benchmark: mixed workload (60% alloc / 40% free), parametrizzato
// per un "size cap": le alloc pescano una size random in [8, cap].
// Sweeppando il cap vediamo come si comporta il workload misto quando
// il lavoro medio si sposta verso classi piu' grandi.
//
// Precalcoliamo l'intera "trace" di operazioni una volta sola (che size
// allocare, quando fare free e su quale indice logico dell'array
// "alive"). Cosi' entrambi gli allocator ripercorrono ESATTAMENTE la
// stessa sequenza di operazioni — non solo la stessa distribuzione, ma
// gli stessi identici eventi nello stesso ordine. L'indice di free e'
// calcolato durante la generazione della trace simulando solo il
// CONTATORE di elementi vivi (che e' deterministico dalla sequenza di
// operazioni stessa), senza bisogno del vettore di puntatori reale.
// =====================================================================

struct MixedOp
{
    bool is_alloc;
    size_t size;      // valido se is_alloc
    size_t free_idx;  // valido se !is_alloc (swap-pop index in "alive")
};

static std::vector<MixedOp> generate_mixed_trace(size_t operations, size_t max_size, std::mt19937 rng)
{
    std::uniform_int_distribution<size_t> size_dist(8, max_size);
    std::uniform_int_distribution<int> action(0, 99);

    std::vector<MixedOp> trace;
    trace.reserve(operations);

    size_t alive_count = 0;
    for (size_t i = 0; i < operations; i++)
    {
        if (alive_count == 0 || action(rng) < 60)
        {
            trace.push_back({true, size_dist(rng), 0});
            alive_count++;
        }
        else
        {
            size_t idx = rng() % alive_count;
            trace.push_back({false, 0, idx});
            alive_count--; // swap-pop: il conteggio scende di uno, sempre
        }
    }
    return trace;
}

static double bench_mixed_myalloc(const std::vector<MixedOp>& trace)
{
    std::vector<void*> alive;
    auto start = Clock::now();
    for (const auto& op : trace)
    {
        if (op.is_alloc)
        {
            
            alive.push_back(MY_MALLOC(op.size));
        }
        else
        {
            MY_FREE(alive[op.free_idx]);
            alive[op.free_idx] = alive.back();
            alive.pop_back();
        }
    }
    for (void* p : alive) MY_FREE(p);
    auto end = Clock::now();
    return ms_since(start, end);
}

static double bench_mixed_malloc(const std::vector<MixedOp>& trace)
{
    std::vector<void*> alive;
    auto start = Clock::now();
    for (const auto& op : trace)
    {
        if (op.is_alloc)
        {
            alive.push_back(LIB_MALLOC(op.size));
        }
        else
        {
            LIB_FREE(alive[op.free_idx]);
            alive[op.free_idx] = alive.back();
            alive.pop_back();
        }
    }
    for (void* p : alive) LIB_FREE(p);
    auto end = Clock::now();
    return ms_since(start, end);
}

// =====================================================================
// main
// =====================================================================

int main()
{
    #if defined(USE_MYALLOC_ONLY)
        printf("*** MODALITÀ: SOLO MYALLOC ***\n");
    #elif defined(USE_GLIBC_MALLOC)
        printf("*** MODALITÀ: SOLO GLIBC MALLOC ***\n");
    #else
        printf("*** MODALITÀ: CONFRONTO MYALLOC vs GLIBC ***\n");
    #endif
    const size_t N = 100000;
    std::mt19937 master_rng(42);

    rusage before{}, after{};

    // -----------------------------------------------------------------
    // Generiamo qui, PRIMA di qualunque benchmark, tutte le sequenze
    // random condivise per i test "a mix" (random sizes / random free
    // order). Ogni sezione pesca da master_rng in un ordine fisso,
    // indipendentemente da quali #if ISOLATE sono attivi.
    // -----------------------------------------------------------------

    std::uniform_int_distribution<size_t> big_dist(8, 16 * 1024);
    std::vector<size_t> sizes_random(N);
    for (auto& s : sizes_random) s = big_dist(master_rng);

    std::uniform_int_distribution<size_t> small_dist(8, 512);
    std::vector<size_t> sizes_free(N);
    for (auto& s : sizes_free) s = small_dist(master_rng);

    std::vector<size_t> free_order(N);
    std::iota(free_order.begin(), free_order.end(), 0);
    std::shuffle(free_order.begin(), free_order.end(), master_rng);

    double t_my, t_lib;

    // -----------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 1
        printf("\n=====================================================\n");
        printf(" Sequential alloc/free (64B) - sanity check rapido\n");
        printf("=====================================================\n");

        getrusage(RUSAGE_SELF, &before);
        t_my = bench_sequential_myalloc(N, 64);
        getrusage(RUSAGE_SELF, &after);

        t_lib = bench_sequential_malloc(N, 64);

        printf("myalloc : %.3f ms\n", t_my);
        printf("malloc  : %.3f ms\n", t_lib);
        printf("ratio   : %.3f\n", t_my / t_lib);
        printf("myalloc arena count : %lu\n", get_arena_count());
        print_rusage_delta("System statistics:", before, after);
        printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
    #endif

    // -----------------------------------------------------------------
    // Sequential alloc/free, sweep su TUTTO SWEEP_SIZES con mediana.
    // Questo e' il test di riferimento: size fissa per run, nessun
    // rumore da un mix di size diverse — se qui perdi in una fascia,
    // e' l'allocator stesso a perdere li', non il pattern del test.
    // -----------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 2
        print_sweep_header("Sequential alloc/free - sweep");
        for (size_t s : SWEEP_SIZES)
        {
            #ifdef ONLY_SIZE
                    if (s != ONLY_SIZE) continue;
            #endif
            size_t n = n_for_size(N, s);
            std::vector<double> runs_my(SWEEP_RUNS), runs_lib(SWEEP_RUNS);
            for (int r = 0; r < SWEEP_RUNS; r++)
            {
                runs_my[r]  = bench_sequential_myalloc(n, s);
                runs_lib[r] = bench_sequential_malloc(n, s);
            }
            print_sweep_row(s, n, SWEEP_RUNS, stats_of(runs_my), stats_of(runs_lib));
        }
        printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
    #endif

    // -----------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 3
        printf("\n=====================================================\n");
        printf(" Random sizes (8-16k), un solo mix di tutto il range\n");
        printf("=====================================================\n");

        getrusage(RUSAGE_SELF, &before);
        t_my = bench_random_myalloc(sizes_random);
        getrusage(RUSAGE_SELF, &after);

        t_lib = bench_random_malloc(sizes_random);

        printf("myalloc : %.3f ms\n", t_my);
        printf("malloc  : %.3f ms\n", t_lib);
        printf("ratio   : %.3f\n", t_my / t_lib);
        printf("myalloc arena count : %lu\n", get_arena_count());
        print_rusage_delta("System statistics:", before, after);

        printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
    #endif

    // -----------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 4
        printf("\n=====================================================\n");
        printf(" Random free order\n");
        printf("=====================================================\n");

        t_my = bench_random_free_myalloc(sizes_free, free_order);
        t_lib = bench_random_free_malloc(sizes_free, free_order);

        printf("myalloc : %.3f ms\n", t_my);
        printf("malloc  : %.3f ms\n", t_lib);
        printf("ratio   : %.3f\n", t_my / t_lib);
        printf("myalloc arena count : %lu\n", get_arena_count());

        printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
    #endif

    // -----------------------------------------------------------------
    // Interleaved alloc/free, sweep su tutte le size.
    // -----------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 5
        print_sweep_header("Interleaved alloc/free - sweep");
        for (size_t s : SWEEP_SIZES)
        {
            #ifdef ONLY_SIZE
                    if (s != ONLY_SIZE) continue;
            #endif
            size_t n = n_for_size(N, s);
            std::vector<double> runs_my(SWEEP_RUNS), runs_lib(SWEEP_RUNS);
            for (int r = 0; r < SWEEP_RUNS; r++)
            {
                runs_my[r]  = bench_interleaved_myalloc(n, s);
                runs_lib[r] = bench_interleaved_malloc(n, s);
            }
            print_sweep_row(s, n, SWEEP_RUNS, stats_of(runs_my), stats_of(runs_lib));
        }
        printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
            printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
    #endif

    // -----------------------------------------------------------------
    // Reuse benchmark, sweep su tutte le size.
    // -----------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 6
        print_sweep_header("Reuse benchmark - sweep");
        for (size_t s : SWEEP_SIZES)
        {
            #ifdef ONLY_SIZE
                    if (s != ONLY_SIZE) continue;
            #endif
            size_t n = n_for_size(N, s);
            std::vector<double> runs_my(SWEEP_RUNS), runs_lib(SWEEP_RUNS);
            for (int r = 0; r < SWEEP_RUNS; r++)
            {
                runs_my[r]  = bench_reuse_myalloc(n, s);
                runs_lib[r] = bench_reuse_malloc(n, s);
            }
            print_sweep_row(s, n, SWEEP_RUNS, stats_of(runs_my), stats_of(runs_lib));
        }
        printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());

        // -------------------------------------------------------------
        // Touch benchmark (page fault reale), sweep su tutte le size.
        // -------------------------------------------------------------
        print_sweep_header("Touch benchmark (page fault) - sweep");
        for (size_t s : SWEEP_SIZES)
        {
            #ifdef ONLY_SIZE
                    if (s != ONLY_SIZE) continue;
            #endif
            size_t n = n_for_size(N, s);
            std::vector<double> runs_my(SWEEP_RUNS), runs_lib(SWEEP_RUNS);
            for (int r = 0; r < SWEEP_RUNS; r++)
            {
                runs_my[r]  = bench_touch_myalloc(n, s);
                runs_lib[r] = bench_touch_malloc(n, s);
            }
            print_sweep_row(s, n, SWEEP_RUNS, stats_of(runs_my), stats_of(runs_lib));
        }
        printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
    #endif

    // -----------------------------------------------------------------
    // Cache locality (read), sweep. Qui il costo e' O(n*size) nel loop
    // temporizzato (tocchiamo ogni byte), quindi n scala su un BUDGET
    // di byte totali invece che sul solito n_for_size.
    // -----------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 7
        {
            constexpr size_t READ_BUDGET_BYTES = 8ull * 1024 * 1024; // ~8MB toccati per size

            print_sweep_header("Cache locality (read) - sweep");
            for (size_t s : SWEEP_SIZES)
            {
                #ifdef ONLY_SIZE
                    if (s != ONLY_SIZE) continue;
                #endif
                size_t n = n_for_touch_budget(READ_BUDGET_BYTES, s);
                std::vector<double> runs_my(SWEEP_RUNS), runs_lib(SWEEP_RUNS);
                for (int r = 0; r < SWEEP_RUNS; r++)
                {
                    runs_my[r]  = bench_read_myalloc(n, s);
                    runs_lib[r] = bench_read_malloc(n, s);
                }
                print_sweep_row(s, n, SWEEP_RUNS, stats_of(runs_my), stats_of(runs_lib));
            }
            printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
        }
    #endif
        // -------------------------------------------------------------
        // Mixed workload (60% alloc / 40% free), sweep sul "size cap"
        // (le alloc pescano random in [8, cap]). Trace rigenerata da
        // uno snapshot dell'rng per ogni cap, cosi' e' identica tra
        // myalloc e malloc ma diversa (e non correlata) tra cap diversi.
        // -------------------------------------------------------------
    #if !defined(ISOLATE) || ISOLATE == 8
        {
            print_sweep_header("Mixed workload (60/40) - sweep per size cap");
            for (size_t s : SWEEP_SIZES)
            {   
                #ifdef ONLY_SIZE
                    if (s != ONLY_SIZE) continue;
                #endif
                size_t operations = n_for_size(N, s);
                std::mt19937 trace_rng(1234); // seed fisso, indipendente da master_rng
                std::vector<double> runs_my(SWEEP_RUNS), runs_lib(SWEEP_RUNS);
                for (int r = 0; r < SWEEP_RUNS; r++)
                {
                    auto trace = generate_mixed_trace(operations, s, trace_rng);
                    runs_my[r]  = bench_mixed_myalloc(trace);
                    runs_lib[r] = bench_mixed_malloc(trace);
                }
                print_sweep_row(s, operations, SWEEP_RUNS, stats_of(runs_my), stats_of(runs_lib));
            }
            printf("\n=====================================================\n");
            printf("Allocator statistics (myalloc):\n");
            printf("Allocations active slabs: %lu\n", get_alloc_active_slab());
            printf("Allocations free blocks: %lu\n", get_alloc_active_free_block());
            printf("Allocations partial free blocks: %lu\n", get_alloc_partial_free_block());
            printf("Allocations partial free space: %lu\n", get_alloc_partial_free_space());
            printf("Allocations new slabs: %lu\n", get_alloc_new_slab());
            printf("Allocations new arenas: %lu\n", get_alloc_new_arena());
             printf("Allocations cross free blocks: %lu\n", get_alloc_cross_free_block());
            printf("Allocations cross free space: %lu\n", get_alloc_cross_free_space());
        }
    #endif

    return 0;
}