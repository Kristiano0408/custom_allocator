#ifndef ALLOCATOR_HPP
#define ALLOCATOR_HPP


#include "block.hpp"
#include "constants.hpp"
#include "free_list_big.hpp"
#include "span_arena.hpp"
#include "size_class_small_data.hpp"

struct small_size
{
    allocator::small::Size_class_data arenas[allocator::small::N_CLASSES]; // Array of size class data for small allocations
    uint32_t arena_has_free_space_bits = 0; // Bitmask to indicate which size classes have arenas with free space
};

struct medium_size
{
    allocator::medium::Span_arena_list_metadata arena_metadata; // Metadata for the list of arenas for medium allocations
};

struct big_size
{
    allocator::big::Free_list free_list[allocator::big::N_CLASSES]; // Array of free lists for big allocations
};

struct Allocator
{
    struct small_size small_size;

    struct medium_size medium_size;

    struct big_size big_size;
   
   
};




#endif // ALLOCATOR_HPP