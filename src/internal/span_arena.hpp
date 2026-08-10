#ifndef SPAN_ARENA_HPP
#define SPAN_ARENA_HPP
#include <cstdint>
#include <cstddef>

#include "free_list_medium.hpp"

namespace allocator::medium
{
    struct Span_arena
    {
        void* owner; // Pointer to the owner of the arena (nullptr if global(allocator), else tcache)
        Span_arena* prev; // Pointer to the previous arena in the linked list
        Span_arena* next; // Pointer to the next arena in the linked list
        Free_list free_list; // Reference to the free list associated with this arena
        void* start; // Start of the arena
        void* end;   // End of the arena
        void* freespace; // Pointer to the next free space in the arena
        size_t size; // Total size of the arena
        size_t capacity; // Total capacity of the arena(number of units)
        size_t remaining; // Remaining free space in the arena(number of units)
        uint64_t live_blocks; // Number of blocks allocated in the arena
        bool is_in_free_space_list; // Flag to indicate if the arena is in the free space list
        bool is_in_free_blocks_list; // Flag to indicate if the arena is in the free blocks list
        int8_t free_space_list_index; // Index of the arena in the free space list
        int8_t free_blocks_list_index; // Index of the arena in the free blocks list

    };

    struct Span_arena_list_metadata
    {
        Span_arena* first_arena; // Pointer to the first arena in the list
        Span_arena* last_arena;  // Pointer to the last arena in the list
        Span_arena* active_arena; // Pointer to the active arena for allocations

        Span_arena* partial_arena_with_free_space[64]; // Array of pointers to arenas with free space for each size class
        uint64_t partial_arena_free_space_available_bits = 0; // Bitmask to indicate which index in partial_arena has a valid arena with free space
        Span_arena* arenas_with_free_blocks[64]; // Array of pointers to arenas with free blocks for each size class
        uint64_t arenas_with_free_blocks_bits = 0; // Bitmask to indicate which index in arenas_with_free_blocks has a valid free list with free blocks
        bool is_in_free_space_list = false; // Flag to indicate if the arena is in the free space list
        int8_t free_space_list_index = -1; // Index of the arena in the free space list
        bool is_in_free_blocks_list = false; // Flag to indicate if the arena is in the free blocks list
        int8_t free_blocks_list_index = -1; // Index of the arena in the free blocks list
    };

    struct alignas(64) Arena_cache 
    {
        static constexpr uint32_t CAPACITY = 128; // tuning da benchmark, parti piccolo
        Span_arena* slots[CAPACITY];
        uint32_t count = 0;
    };

}




#endif // SPAN_ARENA_HPP