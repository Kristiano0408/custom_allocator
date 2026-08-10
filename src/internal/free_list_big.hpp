#ifndef FREE_LIST_BIG_HPP
#define FREE_LIST_BIG_HPP


#include "block.hpp"
#include "constants.hpp"
#include <cassert>


namespace allocator::big
{
    struct Free_list
    {
        Block_header_big* head{}; // Pointer to the head of the free list
        uint16_t count{}; // Number of blocks in the free list

        inline bool empty() const noexcept
        {
            return count == 0;
        }

        inline bool full() const noexcept
        {
            return count == allocator::big::MAX_BLOCKS;
        }
\
    };
       

}


#endif // FREE_LIST_BIG_HPP