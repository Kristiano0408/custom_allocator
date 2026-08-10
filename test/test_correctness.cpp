#include <iostream>
#include <vector>
#include <random>
#include <cassert>
#include <cstring>
#include "../src/internal/myalloc_internal.hpp"

// Simple test helper macros
#define TEST_ASSERT(cond, msg) \
    do { \
        if (!(cond)) { \
            std::cerr << "[FAIL] " << msg << " (Line " << __LINE__ << ")\n"; \
            return false; \
        } \
    } while (0)

// Representative sizes across every range: small, gap 16-32KB, medium, big, mmap
static std::vector<size_t> representative_sizes() {
    return {
        // small (1B - 16KB)
        1, 4, 8, 15, 16, 17, 31, 32, 64, 128, 256, 512, 1024, 4096, allocator::small::MEMORY_THRESHOLD,
        // gap intenzionale 16KB-32KB
        allocator::small::MEMORY_THRESHOLD + 1, 20000, allocator::medium::CLASS_SIZES[0] - 1,
        // medium (32KB - 768KB)
        allocator::medium::CLASS_SIZES[0], 65536, 131072, 262144, 500000, allocator::medium::MEMORY_THRESHOLD,
        // big (768KB - 8MB)
        allocator::big::CLASS_SIZES[0], 1048576, 2097152, 4194304, allocator::big::MEMORY_THRESHOLD,
        // oltre big -> mmap diretto
        allocator::big::MEMORY_THRESHOLD + 1, 12 * 1024 * 1024
    };
}

// 1. Basic Alloc & Free with pattern writing, across every size range
bool test_basic_alloc_free() {
    for (size_t sz : representative_sizes()) {
        const size_t NUM_ITEMS = 50;
        std::vector<unsigned char*> ptrs;
        ptrs.reserve(NUM_ITEMS);

        for (size_t i = 0; i < NUM_ITEMS; ++i) {
            unsigned char* p = (unsigned char*)__malloc(sz);
            TEST_ASSERT(p != nullptr, "Failed to allocate memory for size " + std::to_string(sz));
            std::memset(p, static_cast<int>((i + 1) & 0xFF), sz);
            ptrs.push_back(p);
        }

        for (size_t i = 0; i < NUM_ITEMS; ++i) {
            unsigned char expected = static_cast<unsigned char>((i + 1) & 0xFF);
            for (size_t b = 0; b < sz; ++b) {
                TEST_ASSERT(ptrs[i][b] == expected,
                    "Memory corruption detected for size " + std::to_string(sz) + " item " + std::to_string(i));
            }
        }

        for (auto p : ptrs) {
            __free(p);
        }
    }

    std::cout << "[PASS] Basic Alloc/Free & Integrity test (all size ranges)\n";
    return true;
}

// 2. Alignment Checks, across every size range
bool test_alignment() {
    for (size_t sz : representative_sizes()) {
        void* p = __malloc(sz);
        TEST_ASSERT(p != nullptr, "Failed to allocate memory for alignment test, size " + std::to_string(sz));

        uintptr_t addr = reinterpret_cast<uintptr_t>(p);
        TEST_ASSERT((addr % 8) == 0, "Returned pointer is not 8-byte aligned for size: " + std::to_string(sz));

        __free(p);
    }
    std::cout << "[PASS] Alignment test (all size ranges)\n";
    return true;
}

// 3. Edge Cases
bool test_edge_cases() {
    void* p0 = __malloc(0);
    TEST_ASSERT(p0 == nullptr, "__malloc(0) should return nullptr");

    __free(nullptr); // should not crash

    // Boundary immediatamente sopra ogni soglia: deve finire nel path successivo senza corruzione
    std::vector<size_t> boundary_sizes = {
        allocator::small::MEMORY_THRESHOLD + 1,   // primo byte del gap
        allocator::medium::CLASS_SIZES[0],        // primo byte di medium
        allocator::medium::MEMORY_THRESHOLD + 1,  // primo byte di big
        allocator::big::MEMORY_THRESHOLD + 1,     // primo byte oltre big -> mmap
        allocator::big::MEMORY_THRESHOLD + 5 * 1024 * 1024 // mmap, qualche MB oltre
    };

    for (size_t large_size : boundary_sizes) {
        void* p_large = __malloc(large_size);
        TEST_ASSERT(p_large != nullptr, "Failed to allocate boundary chunk of size " + std::to_string(large_size));

        std::memset(p_large, 0xAA, large_size);

        unsigned char* byte_ptr = (unsigned char*)p_large;
        for (size_t i = 0; i < large_size; ++i) {
            TEST_ASSERT(byte_ptr[i] == 0xAA, "Boundary allocation memory corruption at size " + std::to_string(large_size));
        }
        __free(p_large);
    }

    std::cout << "[PASS] Edge Cases test\n";
    return true;
}

// 4. Memory Reuse & Fragmentation, across every size range
bool test_memory_reuse() {
    for (size_t sz : representative_sizes()) {
        const size_t NUM_ITEMS = 100;
        std::vector<void*> ptrs(NUM_ITEMS);

        for (size_t i = 0; i < NUM_ITEMS; ++i) {
            ptrs[i] = __malloc(sz);
            TEST_ASSERT(ptrs[i] != nullptr, "Failed to allocate block of size " + std::to_string(sz));
        }

        // Libera ogni secondo blocco per creare buchi
        for (size_t i = 0; i < NUM_ITEMS; i += 2) {
            __free(ptrs[i]);
            ptrs[i] = nullptr;
        }

        // Rialloca: dovrebbero riusare gli slot appena liberati
        for (size_t i = 0; i < NUM_ITEMS; i += 2) {
            ptrs[i] = __malloc(sz);
            TEST_ASSERT(ptrs[i] != nullptr, "Failed to reallocate block of size " + std::to_string(sz) + " in freed slot");
        }

        for (size_t i = 0; i < NUM_ITEMS; ++i) {
            if (ptrs[i]) {
                __free(ptrs[i]);
            }
        }
    }

    std::cout << "[PASS] Memory Reuse test (all size ranges)\n";
    return true;
}

// 5. Stress test with random allocations, deallocations, across ALL size ranges
bool test_stress() {
    const size_t NUM_OPS = 50000;
    std::vector<void*> ptrs(1500, nullptr);
    std::vector<size_t> sizes(1500, 0);

    std::mt19937 rng(1337);
    std::uniform_int_distribution<size_t> index_dist(0, ptrs.size() - 1);
    std::uniform_int_distribution<int> bucket_dist(0, 99);

    std::uniform_int_distribution<size_t> small_dist(1, allocator::small::MEMORY_THRESHOLD);
    std::uniform_int_distribution<size_t> gap_dist(allocator::small::MEMORY_THRESHOLD + 1, allocator::medium::CLASS_SIZES[0] - 1);
    std::uniform_int_distribution<size_t> medium_dist(allocator::medium::CLASS_SIZES[0], allocator::medium::MEMORY_THRESHOLD);
    std::uniform_int_distribution<size_t> big_dist(allocator::big::CLASS_SIZES[0], allocator::big::MEMORY_THRESHOLD);
    std::uniform_int_distribution<size_t> mmap_dist(allocator::big::MEMORY_THRESHOLD + 1, allocator::big::MEMORY_THRESHOLD * 3);

    auto pick_size = [&]() -> size_t {
        int bucket = bucket_dist(rng);
        if (bucket < 35) return small_dist(rng);
        if (bucket < 40) return gap_dist(rng);
        if (bucket < 65) return medium_dist(rng);
        if (bucket < 90) return big_dist(rng);
        return mmap_dist(rng);
    };

    for (size_t op = 0; op < NUM_OPS; ++op) {
        size_t idx = index_dist(rng);
        if (ptrs[idx] == nullptr) {
            size_t sz = pick_size();
            ptrs[idx] = __malloc(sz);
            TEST_ASSERT(ptrs[idx] != nullptr, "Stress allocation failed for size " + std::to_string(sz));
            sizes[idx] = sz;

            std::memset(ptrs[idx], static_cast<int>(idx & 0xFF), sz);
        } else {
            unsigned char* bytes = (unsigned char*)ptrs[idx];
            size_t sz = sizes[idx];
            unsigned char expected = static_cast<unsigned char>(idx & 0xFF);
            for (size_t i = 0; i < sz; ++i) {
                if (bytes[i] != expected) {
                    std::cerr << "[FAIL] Stress corruption at op " << op << ", idx " << idx 
                              << ", size " << sz << ", byte " << i 
                              << ": got " << (int)bytes[i] << ", expected " << (int)expected << "\n";
                    return false;
                }
            }

            __free(ptrs[idx]);
            ptrs[idx] = nullptr;
            sizes[idx] = 0;
        }
    }

    for (size_t i = 0; i < ptrs.size(); ++i) {
        if (ptrs[i] != nullptr) {
            __free(ptrs[i]);
        }
    }

    std::cout << "[PASS] Stress test (all size classes, up to a few MB)\n";
    return true;
}

int main() {
    std::cout << "=== RUNNING CORRECTNESS TESTS ===\n";

    bool success = true;
    success &= test_basic_alloc_free();
    success &= test_alignment();
    success &= test_edge_cases();
    success &= test_memory_reuse();
    success &= test_stress();

    if (success) {
        std::cout << "\n>>> ALL TESTS PASSED SUCCESSFULLY! <<<\n";
        return 0;
    } else {
        std::cerr << "\n>>> SOME TESTS FAILED! <<<\n";
        return 1;
    }
}