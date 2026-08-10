#include <vector>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <stdlib.h>

// =====================================================================
// Scelta allocator (stesso schema del test grande)
// =====================================================================
#if defined(USE_GLIBC_MALLOC)
    #define ALLOC(sz)   std::malloc(sz)
    #define FREE(p)     std::free(p)
#else
    #include "../src/internal/myalloc_internal.hpp"
    #define ALLOC(sz)   __malloc(sz)
    #define FREE(p)     __free(p)
#endif

// =====================================================================
// Parametri (puoi alzarli se hai tempo/macchina potente)
// =====================================================================
constexpr size_t N_ITERATIONS     = 8'000'000;   // più iterazioni = profilo più stabile
constexpr size_t WORKING_SET      = 32'768;      // puntatori vivi contemporaneamente
constexpr size_t INTERLEAVED_SIZE = 200'000;

// Seed fisso per ripetibilità
static uint32_t g_seed = 0xC0FFEE;

static inline uint32_t xorshift32() {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 17;
    g_seed ^= g_seed << 5;
    return g_seed;
}

// Size class interessanti sotto i 16 KB
static inline size_t random_size_small() {
    // Distribuzione che colpisce 8, 16, 32, 64, 128, 256, 512, 1024, 2048
    static const size_t classes[] = {8,16,32,64,128,256,512,1024,2048};
    return classes[xorshift32() % 9];
}

static inline size_t random_size_medium() {
    // 4 KB → 16 KB (zona dove di solito inizi a perdere)
    static const size_t classes[] = {4096, 8192, 12288, 16384};
    return classes[xorshift32() % 4];
}

// =====================================================================
// 1. Sequential fisso 64 B (baseline caldo)
// =====================================================================
void run_sequential_64() {
    std::vector<void*> ptrs(WORKING_SET, nullptr);
    for (size_t i = 0; i < N_ITERATIONS; ++i) {
        size_t idx = i % WORKING_SET;
        if (ptrs[idx]) FREE(ptrs[idx]);
        ptrs[idx] = ALLOC(64);
    }
    for (void* p : ptrs) if (p) FREE(p);
}

// =====================================================================
// 2. Sequential size class medie (4-16 KB) – zona critica
// =====================================================================
void run_sequential_medium() {
    std::vector<void*> ptrs(WORKING_SET / 4, nullptr); // meno slot perché blocchi più grandi
    for (size_t i = 0; i < N_ITERATIONS / 4; ++i) {
        size_t idx = i % ptrs.size();
        if (ptrs[idx]) FREE(ptrs[idx]);
        ptrs[idx] = ALLOC(random_size_medium());
    }
    for (void* p : ptrs) if (p) FREE(p);
}

// =====================================================================
// 3. Random size 8-2048 + free random (massima pressione su free-list)
// =====================================================================
void run_random_size_and_free() {
    std::vector<void*> ptrs(WORKING_SET, nullptr);
    for (size_t i = 0; i < N_ITERATIONS; ++i) {
        size_t idx = xorshift32() % WORKING_SET;          // free/alloc non sequenziale
        if (ptrs[idx]) FREE(ptrs[idx]);
        ptrs[idx] = ALLOC(random_size_small());
    }
    for (void* p : ptrs) if (p) FREE(p);
}

// =====================================================================
// 4. Interleaved aggressivo (frammentazione + free non LIFO)
// =====================================================================
void run_interleaved_fragmentation() {
    std::vector<void*> ptrs;
    ptrs.reserve(INTERLEAVED_SIZE);

    for (size_t i = 0; i < N_ITERATIONS / 8; ++i) {
        // Alloc
        ptrs.push_back(ALLOC(128 + (xorshift32() % 384))); // 128-512

        // Free random di elementi non recenti (non LIFO)
        if (ptrs.size() > 64 && (i % 4 == 0)) {
            size_t target = xorshift32() % (ptrs.size() - 32); // evita gli ultimi 32
            if (ptrs[target]) {
                FREE(ptrs[target]);
                ptrs[target] = nullptr;
            }
        }

        // Di tanto in tanto libera un po' di buchi per creare partial slab
        if (ptrs.size() > 1000 && (i % 128 == 0)) {
            for (size_t k = 0; k < 16; ++k) {
                size_t t = xorshift32() % ptrs.size();
                if (ptrs[t]) {
                    FREE(ptrs[t]);
                    ptrs[t] = nullptr;
                }
            }
        }
    }

    for (void* p : ptrs) if (p) FREE(p);
}

// =====================================================================
// 5. Reuse puro (alloc → free totale → riallocazione stessa size)
//     Molto utile per vedere se la free-list è calda o sparsa
// =====================================================================
void run_reuse_hot() {
    constexpr size_t N = 100'000;
    std::vector<void*> ptrs(N);

    // Primo giro (popola)
    for (size_t i = 0; i < N; ++i) ptrs[i] = ALLOC(256);
    for (size_t i = 0; i < N; ++i) FREE(ptrs[i]);

    // Secondo giro (reuse) – questo è il pezzo interessante
    for (size_t rep = 0; rep < 30; ++rep) {
        for (size_t i = 0; i < N; ++i) ptrs[i] = ALLOC(256);
        for (size_t i = 0; i < N; ++i) FREE(ptrs[i]);
    }
}

// =====================================================================
// main – puoi isolare i pattern con -DISOLATE=N
// =====================================================================
int main() {
#if !defined(ISOLATE) || ISOLATE == 1
    run_sequential_64();
#endif
#if !defined(ISOLATE) || ISOLATE == 2
    run_sequential_medium();
#endif
#if !defined(ISOLATE) || ISOLATE == 3
    run_random_size_and_free();
#endif
#if !defined(ISOLATE) || ISOLATE == 4
    run_interleaved_fragmentation();
#endif
#if !defined(ISOLATE) || ISOLATE == 5
    run_reuse_hot();
#endif
    return 0;
}