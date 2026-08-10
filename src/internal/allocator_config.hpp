#ifndef ALLOCATOR_CONFIG_HPP
#define ALLOCATOR_CONFIG_HPP

#include <array>
#include "constants.hpp"
#include "allocation_info.hpp"
#include "slab.hpp"
#include "block.hpp"


constexpr size_t round_up(size_t value, size_t multiple) 
{
    return ((value + multiple - 1) / multiple) * multiple;
}


constexpr size_t payload_for_class_small(uint8_t idx) {
    return allocator::small::CLASS_SIZES[idx];
}

constexpr size_t payload_for_class_medium(uint8_t idx) {
    return allocator::medium::CLASS_SIZES[idx];

}

constexpr size_t payload_for_class_big(uint8_t idx) {
    return allocator::big::CLASS_SIZES[idx];
}

// Constexpr lookup table: size (1..196608) -> size class index
// Eliminates branch misprediction in get_size_class for random workloads
constexpr size_t MAX_FAST_LOOKUP_SMALL =  allocator::small::MEMORY_THRESHOLD; // 16384
constexpr std::array<uint8_t, MAX_FAST_LOOKUP_SMALL + 1> build_size_class_small_lookup() {
    std::array<uint8_t, MAX_FAST_LOOKUP_SMALL + 1> table{};
    uint8_t cls = 0; // persiste tra le iterazioni: CLASS_SIZES_SMALL è ordinato, s è monotona
    for (size_t s = 0; s <= MAX_FAST_LOOKUP_SMALL; ++s) {
        while (cls + 1 < allocator::small::N_CLASSES && allocator::small::CLASS_SIZES[cls] < s)
            cls++;
        table[s] = cls;
    }
    return table;
}


constexpr allocator::small::Allocation_info compute_info_for_class_small(uint8_t idx) 
{
    const size_t payload   = payload_for_class_small(idx);
    const size_t slot      = BLOCK_HEADER_SMALL_SIZE + payload;
    const size_t slab_meta = round_up(sizeof(allocator::small::Slab), slot); // Round up the size of the Slab metadata to the nearest multiple of the slot size so it will be aligned with the blocks in the slab

    const size_t needed    = slab_meta + allocator::small::MIN_BLOCKS_PER_SLAB * slot;
    size_t slab_size = round_up(needed, PAGE_SIZE);
    const size_t max_slab_size = round_up((slab_meta + allocator::small::MAX_BLOCKS_PER_SLAB * slot), PAGE_SIZE);

    if(slab_size > max_slab_size) 
        slab_size = max_slab_size;
    

    

    return allocator::small::Allocation_info{
        (slab_size - slab_meta) / slot,
        allocator::small::ARENA_SIZE / slab_size,
        slot,
        slab_size,
        slab_meta
    };
}

constexpr allocator::small::Allocation_info compute_info_for_class_small_tcache(uint8_t idx) 
{
    const size_t payload   = payload_for_class_small(idx);
    const size_t slot      = BLOCK_HEADER_SMALL_SIZE + payload;
    const size_t slab_meta = round_up(sizeof(allocator::small::Slab), slot); // Round up the size of the Slab metadata to the nearest multiple of the slot size so it will be aligned with the blocks in the slab

    const size_t needed    = slab_meta + allocator::small::BLOCK_PER_SLAB_TCACHE * slot;
    size_t slab_size = round_up(needed, PAGE_SIZE);
   
    return allocator::small::Allocation_info{
        (slab_size - slab_meta) / slot,
        allocator::small::ARENA_SIZE_TCACHE / slab_size,
        slot,
        slab_size,
        slab_meta
    };
}




constexpr std::array<allocator::small::Allocation_info, allocator::small::N_CLASSES> fill_table_info()
{
    std::array<allocator::small::Allocation_info, allocator::small::N_CLASSES> table{};

    for (uint8_t i = 0; i < allocator::small::N_CLASSES; ++i) 
    {
       table[i] = compute_info_for_class_small(i);
    }
    return table;
}

constexpr std::array<allocator::small::Allocation_info, allocator::small::N_CLASSES> fill_table_info_tcache()
{
    std::array<allocator::small::Allocation_info, allocator::small::N_CLASSES> table{};

    for (uint8_t i = 0; i < allocator::small::N_CLASSES; ++i) 
    {
       table[i] = compute_info_for_class_small_tcache(i);
    }
    return table;
}




namespace Allocator_config
{
    struct small
    {
        static constexpr std::array<allocator::small::Allocation_info, allocator::small::N_CLASSES> info_tcache_small = fill_table_info_tcache(); // Array of allocation info for each size class
        static constexpr std::array<allocator::small::Allocation_info, allocator::small::N_CLASSES> info = fill_table_info(); // Array of allocation info for each size class
        static constexpr std::array<uint8_t, MAX_FAST_LOOKUP_SMALL + 1> size_class_lookup = build_size_class_small_lookup(); // Lookup table for size classes
    };
}



#endif // ALLOCATOR_CONFIG_HPP