#ifndef SIZE_CLASS_SMALL_DATA_HPP
#define SIZE_CLASS_SMALL_DATA_HPP   

#include "arena.hpp"
#include "slab.hpp"

namespace allocator::small
{

    struct alignas(64) Size_class_data
    {
        Arena_list_metadata arena_metadata; // Metadata for the list of arenas for this size class
        Slab* active_slab; // Pointer to the active slab for this size class (with virgin blocks)
        Slab_cache_free_block slab_cache_free_block; // Cache of slabs with
        Slab* free_slab_list; // Pointer to the list of slabs with free blocks for this size class(when slab cache is full)
    };

}



#endif // SIZE_CLASS_SMALL_DATA_HPP