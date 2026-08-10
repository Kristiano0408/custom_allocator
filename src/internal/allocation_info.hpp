#ifndef ALLOCATION_INFO_HPP
#define ALLOCATION_INFO_HPP

#include <cstddef>


namespace allocator::small
{
    struct  Allocation_info
    {
        size_t n_block_in_slab;
        size_t n_slab_in_arena;
        size_t slot_size; //block size + header size
        size_t slab_size;
        size_t slab_meta;
    };

    
}







#endif // ALLOCATION_INFO_HPP
