#ifndef MALLOC_BIG_HELPERS_HPP
#define MALLOC_BIG_HELPERS_HPP

#include "allocator.hpp"
#include "constants.hpp"
#include <limits>
using namespace allocator::big;



ALLOCATOR_ALWAYS_INLINE allocator::big::size_class_enum get_big_size_class(size_t size) noexcept
{
     const size_t* first = std::begin(allocator::big::CLASS_SIZES);
    const size_t* last  = std::end(allocator::big::CLASS_SIZES);
    const size_t* it = std::lower_bound(first, last, size);
    size_t idx = (it != last) ? (it - first) : (allocator::big::N_CLASSES - 1);
    return static_cast<allocator::big::size_class_enum>(idx);
}

ALLOCATOR_ALWAYS_INLINE void* __malloc_big(Allocator& allocator, size_t size) noexcept
{
    //static_assert(sizeof(Block_header) % 16 == 0);
    //static_assert(alignof(Block_header) >= alignof(void*));
    allocator::big::size_class_enum size_class = get_big_size_class(size);
    uint8_t class_idx = static_cast<uint8_t>(size_class);

    allocator::big::Free_list& free_list = allocator.big_size.free_list[class_idx]; // Get the free list for the corresponding size class

    Block_header_big* block = free_list.head; // Get the head of the free list


    if(block != nullptr) 
    {   uintptr_t next_block_ptr = *((uintptr_t*)(block + 1)); // Get the address of the next block in the free list
        free_list.head = (Block_header_big*)next_block_ptr; // Update the head of the free list to the next block
        free_list.count--;
        return (void*)(block + 1);
    } 
    else 
    {
        
        // No free blocks available, allocate a new block using mmap
        size_t total_size = allocator::big::CLASS_SIZES[class_idx] + sizeof(Block_header_big);
        size_t mmap_size = round_up(total_size, PAGE_SIZE);
        void* region = mmap(nullptr, mmap_size, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (region == MAP_FAILED) return nullptr;

        Block_header_big* header = (Block_header_big*)region;
        header->type = allocation_type::BIG;
        header->mmap_size = mmap_size;
        header->size_class_index = class_idx;
        return (void*)(header + 1);
    }



}


ALLOCATOR_ALWAYS_INLINE void __free_big(Allocator& allocator, Block_header_big* header) noexcept
{
    uint8_t idx = header->size_class_index;
    allocator::big::Free_list& free_list = allocator.big_size.free_list[idx];
    
    if(free_list.full()) 
    {
        // Free the block using munmap if the free list is full
        munmap((void*)header, header->mmap_size);
    } 
    else 
    {
        uint64_t block_address = (uint64_t)(free_list.head);
        *((uintptr_t*)header + 1) = block_address; // Store the address of the next block in the header
        free_list.head = header;
        free_list.count++;  
    }
    


    return;

}



#endif // MALLOC_BIG_HELPERS_HPP