#ifndef ARENA_HPP
#define ARENA_HPP

#include "slab.hpp"
#include "block.hpp"

namespace allocator::small
{
    struct Slab; // Forward declaration of Slab struct

    struct alignas(16) Arena
    {
        void* owner; // Pointer to the owner of the arena (nullptr if global(allocator), else tcache)
        Arena* prev = nullptr;
        Arena* next = nullptr;
        void* start;
        void* freespace;
        void* end;
        uint32_t live_slabs = 0; // Number of slabs with at least one allocated block
        bool has_free_space; // Flag to indicate if the arena has free space for new slabs
        bool is_in_partial_arena_list_free_space = false; // Flag to indicate if the arena is in the partial arena list
        int8_t index_in_partial_arena_list_free_space = -1; // Index of the arena in the partial arena list
    };

    struct Arena_list_metadata
    {
        Arena* first_arena = nullptr;
        Arena* last_arena = nullptr;
        Arena* active_arena = nullptr;
        Arena* partial_arena_with_free_space[64] = {nullptr}; // Array of pointers to arenas with free space for each size class
        uint64_t partial_arena_free_space_available_bits = 0; // Bitmask to indicate which index in partial_arena has a valid arena with free space
    };

    struct Arena_superchunk 
    {
    static constexpr uint64_t ARENAS_PER_CHUNK = 32; // ammortizza il costo mmap di 32x
    char* current = nullptr;
    char* chunk_end = nullptr;
    };

    struct alignas(64) Arena_cache 
    {
        static constexpr uint32_t CAPACITY = 8; // tuning da benchmark, parti piccolo
        Arena* slots[CAPACITY];
        uint32_t count = 0;
    };


}


#endif // ARENA_HPP