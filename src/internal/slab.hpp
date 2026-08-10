#ifndef SLAB_HPP
#define SLAB_HPP

#include <cstdint>
#include "constants.hpp"

namespace allocator::small
{

    


    struct Arena; // Forward declaration of Arena struct

    struct Slab
    {
        Arena* arena; // Pointer to the arena that owns this slab
        void* start; // Pointer to the start of the slab's memory region
        void* current;
        void* end; // Pointer to the end of the slab's memory region
        Slab* next_slab_in_free_list = nullptr; // Pointer to the next slab in the free list(global cache by size class)
        uint64_t free_block_bitmap = 1; // Bitmap to track free blocks in the slab
        uint16_t capacity; // Total number of blocks in the slab
        uint16_t remaining; // Number of remaining free blocks in the slab
        uint16_t allocated_blocks; // Number of allocated blocks in the slab
        size_class_enum size_class;
        bool is_in_slab_cache = false; // Flag to indicate if the slab is in the slab cache
        bool is_in_free_list = false; // Flag to indicate if the slab is in the free list
        int16_t index_in_slab_cache = -1; // Index of the slab in the slab cache
        
    };

    struct Slab_cache_entry
    {
        Slab*  slab  = nullptr;
        Arena* arena = nullptr;          
    };

   

    struct Slab_cache_free_block
    {
        Slab_cache_entry entries[512]; // Array of entries for slabs with free blocks
        uint64_t bitmap_array[8] = {0}; // Bitmap to track which entries in the array are valid
        uint8_t bitmap_global = 0; // Bitmask to indicate which index 


    };

}






#endif // SLAB_HPP