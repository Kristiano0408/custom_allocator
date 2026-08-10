#ifndef BLOCK_HPP
#define BLOCK_HPP

#include <cstdint>
#include <cstddef>


enum class allocation_type : uint8_t
{
    SMALL, //slab allocation
    MEDIUM, //allocation big arena
    BIG, //allocation big mmap with freelist
    MMAP //allocation big mmap without freelist

    
};


    struct alignas(8) Block_header_small //8\ byte header
    { 
        bool is_in_tcache; // Flag to indicate if the block is in the tcache
        char _padding[3]; // Padding to ensure 8-byte alignment
        uint16_t n_block_in_slab;
        uint8_t  size_class_index;
        allocation_type type; // Type of allocation (SLAB or MMAP)

    };

    constexpr size_t BLOCK_HEADER_SMALL_SIZE = sizeof(Block_header_small);

namespace allocator::medium
{
    struct Span_arena; // Forward declaration of Span_arena
}

    struct alignas(8) Block_header_medium
    {
        
        allocator::medium::Span_arena* arena; // Pointer to the arena that owns this block
        uint32_t n_unit; // Nfirst unit index of the block in the arena
        uint8_t size_class_index; // Index of the size class for medium allocations
        bool is_in_tcache; // Flag to indicate if the block is in the tcache
        char _padding[1]; // Padding to ensure 8-byte alignment
        allocation_type type; // Type of allocation (MEDIUM or MMAP)
       
        

    };

    constexpr size_t BLOCK_HEADER_MEDIUM_SIZE = sizeof(Block_header_medium);



    struct alignas(8) Block_header_big
    {
        uint32_t mmap_size; // Size of the memory-mapped region for big allocations
        uint8_t size_class_index; // Index of the size class for big allocations
        char _padding[2]; // Padding to ensure 8-byte alignment
        allocation_type type; // Type of allocation (BIG or MMAP)
        
    };

    constexpr size_t BLOCK_HEADER_BIG_SIZE = sizeof(Block_header_big);






#endif // BLOCK_HPP