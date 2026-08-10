#ifndef TCACHE_HPP
#define TCACHE_HPP

#include <cstddef>
#include <cstdint>
#include "span_arena.hpp"
#include "size_class_small_data.hpp"

struct Small_tcache
{
    allocator::small::Size_class_data size_class_data[allocator::small::N_CLASSES]; // Array of pointers to size class data for small allocations
    uint32_t arena_has_free_space_bits = 0; // Bitmask to indicate which size classes have arenas with free space
    size_t cached_bytes = 0; // Total number of bytes cached in the tcache

    bool is_full(size_t bytes) const
    {
        return cached_bytes + bytes > allocator::small::MAX_SIZE_TCACHE;
    }

};

struct Medium_tcache
{
    allocator::medium::Span_arena_list_metadata arena_metadata; // Metadata for the list of arenas for medium allocations
    size_t cached_bytes = 0; // Total number of bytes cached in the tcache

    bool is_full(size_t bytes) const
    {
        return cached_bytes + bytes > allocator::medium::MAX_SIZE_TCACHE;
    }

};
struct Tcache
{

    Small_tcache small_tcache{};
    Medium_tcache medium_tcache{};



};


















#endif // TCACHE_HPP