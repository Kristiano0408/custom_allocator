#ifndef FREE_LIST_MEDIUM_HPP
#define FREE_LIST_MEDIUM_HPP
#include "span_arena.hpp"
#include "block.hpp"
#include "constants.hpp"

namespace allocator::medium
{
    struct Metadata_medium
    {
        bool has_metadata; // Flag to indicate if the block has metadata
        uint8_t distance;
        uint8_t size_class_index; // Index of the size class for this block(not in every unity, only in the first block of a multi-block allocation)
        
    };

    struct Free_list 
    {
        inline static constexpr size_t MAX_BLOCKS = ARENA_SIZE / ALLOCATION_UNIT; // Maximum number of blocks in the free list
        inline static constexpr size_t MAX_BLOCKS_MASK = MAX_BLOCKS - 1; // Mask for wrapping around the free list
        inline static constexpr size_t N_BITMAP = (MAX_BLOCKS + 63) / 64; // Number of 64-bit integers needed for the bitmap

        Metadata_medium blocks_metadata[MAX_BLOCKS]; // Array of pointers to free blocks
        uint64_t bitmap[N_BITMAP]; // Bitmap to track free blocks
        uint64_t bitmap_global; // Global bitmap to track which 64-bit integers in the bitmap have free blocks


    };
}








#endif // FREE_LIST_MEDIUM_HPP