#ifndef MALLOC_MEDIUM_HELPERS_HPP
#define MALLOC_MEDIUM_HELPERS_HPP
#include <sys/mman.h>
#include "allocator.hpp"
#include "../../include/myalloc_attributes.h"

#include "span_arena.hpp"
#include "free_list_medium.hpp"
#include "tcache.hpp"


using namespace allocator::medium;

extern allocator::medium::Arena_cache global_arena_cache;

namespace allocator::medium
{
    ALLOCATOR_ALWAYS_INLINE bool arena_cache_push(Span_arena* region) 
    {
        if (global_arena_cache.count >= allocator::medium::Arena_cache::CAPACITY) return false;
            global_arena_cache.slots[global_arena_cache.count++] = region;
        return true;
    }
    
    ALLOCATOR_ALWAYS_INLINE Span_arena* arena_cache_pop() 
    {
        if (global_arena_cache.count == 0) return nullptr;
            return static_cast<Span_arena*>(global_arena_cache.slots[--global_arena_cache.count]);
    }   
}





ALLOCATOR_ALWAYS_INLINE bool is_free(uint32_t n_unit, allocator::medium::Free_list& free_list)
{
    uint8_t n_bitmap = n_unit / 64;
    if(n_bitmap >= allocator::medium::Free_list::N_BITMAP)
    {
        // Invalid n_unit, out of bounds
        return false;
    }
    uint64_t* bitmap = &free_list.bitmap[n_bitmap];
    return ((*bitmap >> (n_unit % 64)) & 1) == 1; // Check if the block is free in the bitmap
}

ALLOCATOR_ALWAYS_INLINE allocator::medium::size_class_enum get_size_class_medium(size_t size)
{
    size_t needed = size + sizeof(Block_header_medium);
    const size_t* first = std::begin(allocator::medium::CLASS_SIZES);
    const size_t* last  = std::end(allocator::medium::CLASS_SIZES);
    const size_t* it = std::lower_bound(first, last, needed);
    size_t idx = (it != last) ? (it - first) : (allocator::medium::N_CLASSES - 1);
    return static_cast<allocator::medium::size_class_enum>(idx);
}

ALLOCATOR_ALWAYS_INLINE void* __malloc_medium(Allocator& allocator, Tcache& tcache, size_t size) noexcept
{
    allocator::medium::size_class_enum size_class = get_size_class_medium(size);
    uint8_t class_idx = static_cast<uint8_t>(size_class);

    Span_arena_list_metadata& arena_metadata = allocator.medium_size.arena_metadata;

    //first try to allocate from the active arena free space, the partial, the free blocks list, and finally create a new arena if needed

    if(arena_metadata.active_arena != nullptr)
    {
        
        Span_arena* arena = arena_metadata.active_arena;
        if(arena->remaining != 0 && arena->remaining >= UNIT_COUNT[class_idx])
        {
            // There is enough free space in the active arena, so we can allocate from it
            arena->remaining -= UNIT_COUNT[class_idx];
            arena->live_blocks += UNIT_COUNT[class_idx];
            
            Block_header_medium* header = (Block_header_medium*)(arena->freespace);
            header->arena = arena;
            header->n_unit = (uint32_t)((char*)(arena->freespace) - (char*)(arena->start)) / ALLOCATION_UNIT;
            header->size_class_index = class_idx;
            header->type = allocation_type::MEDIUM;
            arena->freespace = (void*)((char*)(arena->freespace) + UNIT_COUNT[class_idx] * ALLOCATION_UNIT);
            return (void*)(header + 1); // Return the pointer to the memory after the header
        }
    }

        //we have to find a partial arena with free space
    uint8_t partial_arena_index = std::__countr_zero(arena_metadata.partial_arena_free_space_available_bits);
    if(partial_arena_index < 64 && arena_metadata.partial_arena_with_free_space[partial_arena_index] != nullptr)
    {
            Span_arena* partial_arena = arena_metadata.partial_arena_with_free_space[partial_arena_index];
            if(partial_arena->remaining != 0 && partial_arena->remaining >= UNIT_COUNT[class_idx])
            {
                // There is enough free space in the partial arena, so we can allocate from it
                partial_arena->remaining -= UNIT_COUNT[class_idx];
                partial_arena->live_blocks += UNIT_COUNT[class_idx];
               
                Block_header_medium* header = (Block_header_medium*)(partial_arena->freespace);
                header->arena = partial_arena;
                header->n_unit = (uint32_t)((char*)(partial_arena->freespace) - (char*)(partial_arena->start)) / ALLOCATION_UNIT;
                header->size_class_index = class_idx;
                header->type = allocation_type::MEDIUM;
                partial_arena->freespace = (void*)((char*)(partial_arena->freespace) + UNIT_COUNT[class_idx] * ALLOCATION_UNIT);
                return (void*)(header + 1); // Return the pointer to the memory after the header
            }
    }
    
    //we have to find a free block in the free blocks list
    if(arena_metadata.active_arena != nullptr)
    {
        Span_arena* arena = arena_metadata.active_arena;
        allocator::medium::Free_list& free_list = arena->free_list;
        uint8_t index_bitmap = std::__countr_zero(free_list.bitmap_global);
        if(index_bitmap < allocator::medium::Free_list::N_BITMAP)
        {
            uint64_t* bitmap_array = free_list.bitmap;
            uint64_t* bitmap = &free_list.bitmap[index_bitmap];

            if(*bitmap != 0) // There is at least one free block in this bitmap
            {
                uint32_t n_unit = index_bitmap * 64 + std::__countr_zero(*bitmap); // Find the first free block in the bitmap
                uint8_t block_size_class_index = free_list.blocks_metadata[n_unit].size_class_index;
                if(n_unit + UNIT_COUNT[class_idx] <= allocator::medium::Free_list::MAX_BLOCKS && UNIT_COUNT[class_idx] <= UNIT_COUNT[block_size_class_index])
                {
                        // Mark the block as allocated in the bitmap
                    if(n_unit % 64 + UNIT_COUNT[class_idx] > 64)
                    {
                                // The allocation spans across two bitmap entries
                        uint8_t first_bitmap_bits = 64 - (n_unit % 64);
                        uint8_t second_bitmap_bits = UNIT_COUNT[class_idx] - first_bitmap_bits;
                        bitmap_array[index_bitmap] &= ~((uint64_t)UNIT_MASK[first_bitmap_bits] << (n_unit % 64));
                        bitmap_array[index_bitmap + 1] &= ~((uint64_t)UNIT_MASK[second_bitmap_bits]);
                    }
                    else
                    {
                        // The allocation fits within a single bitmap entry
                        bitmap_array[index_bitmap] &= ~((uint64_t)UNIT_MASK[UNIT_COUNT[class_idx]] << (n_unit % 64));
                    }
                    arena->live_blocks += UNIT_COUNT[class_idx]; // Increase the number of live blocks in the arena
                    Metadata_medium& block_metadata = free_list.blocks_metadata[n_unit];
                    block_metadata.has_metadata = true;
                    block_metadata.size_class_index = class_idx;
                    block_metadata.distance = 0; // This is the head of the block, so distance is 0
                    Block_header_medium* header = (Block_header_medium*)((char*)(arena->start) + n_unit * ALLOCATION_UNIT);
                    header->arena = arena;
                    header->n_unit = n_unit;
                    header->size_class_index = class_idx;
                    header->type = allocation_type::MEDIUM;

                    if(UNIT_COUNT[class_idx] < UNIT_COUNT[block_size_class_index])
                    {
                            // If the allocated block is smaller than the free block, we need to update the metadata of the remaining free block
                        uint32_t remaining_n_unit = n_unit + UNIT_COUNT[class_idx];
                        uint8_t difference_in_units = UNIT_COUNT[block_size_class_index] - UNIT_COUNT[class_idx];
                        Metadata_medium& remaining_block_metadata = free_list.blocks_metadata[remaining_n_unit];
                        remaining_block_metadata.has_metadata = true;
                        remaining_block_metadata.size_class_index = block_size_class_index;
                        remaining_block_metadata.distance = 0; // This is the head of the remaining block, so distance is 0
                        for(uint8_t i = 1; i < difference_in_units; ++i)
                        {
                            free_list.blocks_metadata[remaining_n_unit + i].has_metadata = false;
                            free_list.blocks_metadata[remaining_n_unit + i].size_class_index = 0; // Reset the size class index for the merged blocks
                            free_list.blocks_metadata[remaining_n_unit + i].distance = i; // Update the distance for the remaining blocks
                        }
                    }
                    return (void*)(header + 1); // Return the pointer to the memory after the header
                }   
                
            }
        }
        
    }
        //we have to find a free block in the free blocks list of the partial arenas
    uint8_t free_blocks_index = std::__countr_zero(arena_metadata.arenas_with_free_blocks_bits);
    if(free_blocks_index < 64 && arena_metadata.arenas_with_free_blocks[free_blocks_index] != nullptr)
    {
        Span_arena* arena = arena_metadata.arenas_with_free_blocks[free_blocks_index];
        allocator::medium::Free_list& free_list = arena->free_list;
        uint64_t* bitmap_array = free_list.bitmap;
        uint8_t index_bitmap = std::__countr_zero(free_list.bitmap_global);
        if(index_bitmap < allocator::medium::Free_list::N_BITMAP)
        {
            uint64_t* bitmap = &free_list.bitmap[index_bitmap];
            
                
            if(*bitmap != 0) // There is at least one free block in this bitmap
            {
                uint32_t n_unit = index_bitmap * 64 + std::__countr_zero(*bitmap); // Find the first free block in the bitmap
                Metadata_medium& block_metadata = free_list.blocks_metadata[n_unit];
                uint8_t block_size_class_index = block_metadata.size_class_index;
                if(n_unit + UNIT_COUNT[class_idx] <= allocator::medium::Free_list::MAX_BLOCKS && UNIT_COUNT[class_idx] <= UNIT_COUNT[block_size_class_index])
                {
                    // Mark the block as allocated in the bitmap
                    if(n_unit % 64 + UNIT_COUNT[class_idx] > 64)
                    {
                            // The allocation spans across two bitmap entries
                        uint8_t first_bitmap_bits = 64 - (n_unit % 64);
                        uint8_t second_bitmap_bits = UNIT_COUNT[class_idx] - first_bitmap_bits;
                        bitmap_array[index_bitmap] &= ~((uint64_t)UNIT_MASK[first_bitmap_bits] << (n_unit % 64));
                        bitmap_array[index_bitmap + 1] &= ~((uint64_t)UNIT_MASK[second_bitmap_bits]);
                    }
                    else
                        bitmap_array[index_bitmap] &= ~((uint64_t)UNIT_MASK[UNIT_COUNT[class_idx]] << (n_unit % 64));

                    arena->live_blocks += UNIT_COUNT[class_idx]; // Increase the number of live blocks in the arena
                    Metadata_medium& block_metadata = free_list.blocks_metadata[n_unit];
                    block_metadata.has_metadata = true;
                    block_metadata.size_class_index = class_idx;
                    block_metadata.distance = 0; // This is the head of the block, so distance is 0
                    Block_header_medium* header = (Block_header_medium*)((char*)(arena->start) + n_unit * ALLOCATION_UNIT);
                    header->arena = arena;
                    header->n_unit = n_unit;
                    header->size_class_index = class_idx;
                    header->type = allocation_type::MEDIUM;
                    if(UNIT_COUNT[class_idx] < UNIT_COUNT[block_size_class_index])
                    {
                                // If the allocated block is smaller than the free block, we need to update the metadata of the remaining free block
                        uint32_t remaining_n_unit = n_unit + UNIT_COUNT[class_idx];
                        uint8_t difference_in_units = UNIT_COUNT[block_size_class_index] - UNIT_COUNT[class_idx];
                        Metadata_medium& remaining_block_metadata = free_list.blocks_metadata[remaining_n_unit];
                        remaining_block_metadata.has_metadata = true;
                        remaining_block_metadata.size_class_index = block_size_class_index;
                        remaining_block_metadata.distance = 0; // This is the head of the remaining block, so distance is 0
                        for(uint8_t i = 1; i < difference_in_units; ++i)
                        {
                            free_list.blocks_metadata[remaining_n_unit + i].has_metadata = false;
                            free_list.blocks_metadata[remaining_n_unit + i].size_class_index = 0; // Reset the size class index for the merged blocks
                            free_list.blocks_metadata[remaining_n_unit + i].distance = i; // Update the distance for the remaining blocks
                        }
                    }
                    return (void*)(header + 1); // Return the pointer to the memory after the header
                }
            }
        }
    }
    
    //we have to create a new arena and allocate from it
    size_t total_size = allocator::medium::ARENA_SIZE + sizeof(Span_arena); // Total size of the arena including the metadata


   
    Span_arena* new_arena = allocator::medium::arena_cache_pop();
    if(new_arena == nullptr)
    {   
         void* arena_ptr = mmap(nullptr, total_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if(arena_ptr == MAP_FAILED)
            return nullptr; // mmap failed, return nullptr
        new_arena = (Span_arena*)arena_ptr;
    }
    else
    {
        for(uint8_t i = 0; i < allocator::medium::Free_list::N_BITMAP; ++i)
        {
            new_arena->free_list.bitmap[i] = 0ULL; // Mark all blocks as not free in the bitmap they arent allocated yet, so they are not free
        }
        for (uint32_t i = 0; i < allocator::medium::Free_list::MAX_BLOCKS; ++i)
        {
            new_arena->free_list.blocks_metadata[i].has_metadata = false;
            new_arena->free_list.blocks_metadata[i].size_class_index = 0;
            new_arena->free_list.blocks_metadata[i].distance = 0;
        }

    }
    arena_metadata.active_arena = new_arena;
   
    new_arena->next = nullptr;
    new_arena->prev = arena_metadata.last_arena;
    if (arena_metadata.last_arena) 
        arena_metadata.last_arena->next = new_arena; 
    else
        arena_metadata.first_arena = new_arena; 
    
    arena_metadata.last_arena = new_arena;
    new_arena->start = (void*)((char*)new_arena + sizeof(Span_arena));
    new_arena->end = (void*)((char*)new_arena + total_size);
    new_arena->size = total_size;
    new_arena->capacity = allocator::medium::ARENA_SIZE / ALLOCATION_UNIT;
    new_arena->remaining = new_arena->capacity - UNIT_COUNT[class_idx];
    new_arena->is_in_free_space_list = false;
    new_arena->is_in_free_blocks_list = false;
    new_arena->free_space_list_index = -1;
    new_arena->free_blocks_list_index = -1;
    

    new_arena->live_blocks = UNIT_COUNT[class_idx];
    new_arena->freespace = (void*)((char*)(new_arena->start) + UNIT_COUNT[class_idx] * ALLOCATION_UNIT);
    Block_header_medium* header = (Block_header_medium*)(new_arena->start);
    header->arena = new_arena;
    header->n_unit = 0;
    header->size_class_index = class_idx;
    header->type = allocation_type::MEDIUM;
    new_arena->free_list.blocks_metadata[0].has_metadata = true;
    new_arena->free_list.blocks_metadata[0].size_class_index = class_idx;
    new_arena->free_list.blocks_metadata[0].distance = 0; // This is the head of the block, so distance is 0
    new_arena->free_list.bitmap[0] &= ~((uint64_t)UNIT_MASK[UNIT_COUNT[class_idx]]); // Mark the block as allocated in the bitmap

    //insert it in the free space list if it has remaining space
    if(new_arena->remaining > 0)
    {
        uint8_t free_space_index = std::__countr_zero(~arena_metadata.partial_arena_free_space_available_bits);
        if(free_space_index < 64)
        {
            arena_metadata.partial_arena_with_free_space[free_space_index] = new_arena;
            arena_metadata.partial_arena_free_space_available_bits |= (1ULL << std::__countr_zero(~arena_metadata.partial_arena_free_space_available_bits));
            new_arena->is_in_free_space_list = true;
            new_arena->free_space_list_index = free_space_index;
        }
    }

    return (void*)(header + 1); // Return the pointer to the memory after the header

}

ALLOCATOR_ALWAYS_INLINE void __free_medium(Allocator& allocator, Tcache& tcache, Block_header_medium* header) noexcept
{
    uint8_t size_class_index = header->size_class_index;
    Span_arena* arena = header->arena;
    uint32_t n_unit = header->n_unit;

    Span_arena_list_metadata& arena_metadata = allocator.medium_size.arena_metadata;


    if(!arena) //fall back to mmap if arena is null(almost impossible)
    {
        return;

    }
    else
    {
        if(arena->live_blocks == arena->capacity) //if the arena is full, we can add it to the free blocks list
        {
            if(!arena->is_in_free_blocks_list)
            {
                uint8_t free_blocks_index = std::__countr_zero(~arena_metadata.arenas_with_free_blocks_bits);
                if(free_blocks_index < 64)
                {
                    arena_metadata.arenas_with_free_blocks[free_blocks_index] = arena;
                    arena_metadata.arenas_with_free_blocks_bits |= (1ULL << free_blocks_index);
                    arena->is_in_free_blocks_list = true;
                    arena->free_blocks_list_index = free_blocks_index;
                }
            }
        }
       
        arena->live_blocks -= UNIT_COUNT[size_class_index]; // Decrease the number of live blocks in the arena
        allocator::medium::Free_list& free_list = arena->free_list;
        
        uint64_t* bitmap_array = free_list.bitmap;
        uint8_t n_bitmap = n_unit / 64;
        if(n_bitmap >= allocator::medium::Free_list::N_BITMAP)
        {
            // Invalid n_unit, out of bounds
            return;
        }
        if(n_unit + UNIT_COUNT[size_class_index] > allocator::medium::Free_list::MAX_BLOCKS)
        {
            // Invalid n_unit, out of bounds
            return;
        }

        uint32_t start = n_unit;
        uint32_t count = UNIT_COUNT[size_class_index];
        uint32_t end   = start + count;

        uint32_t n_first_bitmap = start / 64;
        uint32_t n_last_bitmap  = (end - 1) / 64;

        uint32_t bit_in_first = start % 64;
        uint32_t bit_in_last  = (end - 1) % 64;
        if(n_first_bitmap == n_last_bitmap)
        {
            uint64_t* bitmap = &bitmap_array[n_first_bitmap];
            *bitmap |= ((uint64_t)UNIT_MASK[size_class_index] << (n_unit % 64)); // Mark the block as free in the bitmap

        }
        else
        {
            // Mark the first bitmap
            uint64_t* first_bitmap = &bitmap_array[n_first_bitmap];
            *first_bitmap |= (~0ULL << bit_in_first); // Mark the block as free in the first bitmap

            // Mark the last bitmap
            uint64_t* last_bitmap = &bitmap_array[n_last_bitmap];
            *last_bitmap |= (~0ULL >> (63 - bit_in_last)); // Mark the block as free in the last bitmap
        }
      
        
        //find left and right indexse of this block and merge if they are free
        bool left_exist = false, right_exist = false;

        if(n_unit + UNIT_COUNT[size_class_index] < allocator::medium::Free_list::MAX_BLOCKS)
            left_exist = true;
        if(n_unit > 0)
            right_exist = true;

        Metadata_medium& block_metadata = free_list.blocks_metadata[n_unit];

        if(left_exist && is_free(n_unit + UNIT_COUNT[size_class_index], free_list)) // if it is free, left is alweay a head
        {
            // Merge with the next block if it's free
            uint32_t next_n_unit = n_unit + UNIT_COUNT[size_class_index];
            Metadata_medium& next_block_metadata = free_list.blocks_metadata[next_n_unit];

            if(next_block_metadata.has_metadata)[[likely]] //if the allocatiosn are correct, left is always a head, so it should have metadata
            {
                if(UNIT_COUNT[next_block_metadata.size_class_index] + UNIT_COUNT[size_class_index] > UNIT_COUNT.back())
                {
                    //we cannot merge the blocks because the merged block would exceed the maximum size class, so we just return and leave them as separate blocks
                    
                }
                else
                {
                    // Update the metadata of the merged block
                    uint8_t new_unit_count = UNIT_COUNT[next_block_metadata.size_class_index] + UNIT_COUNT[size_class_index];
                    uint8_t new_size_class_index = new_unit_count -1;
                    uint8_t lefts_units = UNIT_COUNT[next_block_metadata.size_class_index];
                    for(uint8_t i = 0; i < lefts_units; ++i)
                    //maybe in future we can use avx2 or avx512 to do this faster, but for now we just use a simple loop
                    {
                        free_list.blocks_metadata[next_n_unit + i].distance = UNIT_COUNT[size_class_index] + i;
                        free_list.blocks_metadata[next_n_unit + i].size_class_index = 0; // Reset the size class index for the merged blocks(we can set it to 0, it doesnt matter, because the head block will have the correct size class index)
                        free_list.blocks_metadata[next_n_unit + i].has_metadata = false; // Mark the merged blocks as not having metadata
                    }
                    block_metadata.size_class_index = new_size_class_index; // Update the size class index of the head block
                    size_class_index = new_size_class_index; // Update the size class index for the current block as well
                    
                }
                

            }
            else
            {
                // This should not happen if the allocations are correct, but we can handle it gracefully
                // For example, we can log an error or assert in debug mode
            }
        }

        if(right_exist && is_free(n_unit - 1, free_list)) // if it is free, right is alweay a tail 
        {
            // Merge with the previous block if it's free
            uint32_t prev_n_unit = n_unit - 1;
            Metadata_medium& prev_block_metadata = free_list.blocks_metadata[prev_n_unit];

            if(!prev_block_metadata.has_metadata)[[likely]] //if the allocatiosn are correct, right is always a tail, so it should not have metadata, only distance 
            {

                //find the head of the previous block by using the distance
                uint32_t head_n_unit = prev_n_unit - prev_block_metadata.distance;
                Metadata_medium& head_block_metadata = free_list.blocks_metadata[head_n_unit];
                if(UNIT_COUNT[head_block_metadata.size_class_index] + UNIT_COUNT[size_class_index] > UNIT_COUNT.back())
                {
                    //we cannot merge the blocks because the merged block would exceed the maximum size class, so we just return and leave them as separate blocks
                    
                }
                else
                {
                    // Update the metadata of the merged block
                    uint8_t new_unit_count = UNIT_COUNT[head_block_metadata.size_class_index] + UNIT_COUNT[size_class_index];
                    uint8_t new_size_class_index =  new_unit_count -1;
                    for(uint8_t i = 0; i < UNIT_COUNT[size_class_index]; ++i)
                    //maybe in future we can use avx2 or avx512 to do this faster, but for now we just use a simple loop
                    {
                        free_list.blocks_metadata[n_unit + i].distance = UNIT_COUNT[head_block_metadata.size_class_index] + i;
                        free_list.blocks_metadata[n_unit + i].size_class_index = 0; // Reset the size class index for the merged blocks(we can set it to 0, it doesnt matter, because the head block will have the correct size class index)
                        free_list.blocks_metadata[n_unit + i].has_metadata = false; // Mark the merged blocks as not having metadata
                    }
                    head_block_metadata.size_class_index = new_size_class_index; // Update the size class index of the head block
                    size_class_index = new_size_class_index; // Update the size class index for the current block as well
                    
                }
                

            }
            else
            {
                // This should not happen if the allocations are correct, but we can handle it gracefully
                // For example, we can log an error or assert in debug mode
            }
        }

        
        
    }

    if(arena->live_blocks == 0)
    {
        if(arena_metadata.active_arena == arena)
        {
            // If the arena is the active arena, we need to update the active arena pointer
            arena_metadata.active_arena = nullptr;
        }
        if(arena->is_in_free_space_list)
        {
            // Remove the arena from the free space list
            arena->is_in_free_space_list = false;
            if(arena->free_space_list_index >= 0 && arena->free_space_list_index < 64)
                arena_metadata.partial_arena_with_free_space[arena->free_space_list_index] = nullptr;

        }
        if(arena->is_in_free_blocks_list)
        {
            // Remove the arena from the free blocks list
            arena->is_in_free_blocks_list = false;
            if(arena->free_blocks_list_index >= 0 && arena->free_blocks_list_index < 64)
                arena_metadata.arenas_with_free_blocks[arena->free_blocks_list_index] = nullptr;
        }
        if(arena->next)
            arena->next->prev = arena->prev;
        if(arena->prev)
            arena->prev->next = arena->next;
        if(arena_metadata.first_arena == arena)
            arena_metadata.first_arena = arena->next;
        if(arena_metadata.last_arena == arena)
            arena_metadata.last_arena = arena->prev;

        bool push = allocator::medium::arena_cache_push(arena);
        if(!push)
            munmap(arena, arena->size);
    }

    return;
    
      
  

    
}



#endif // MALLOC_MEDIUM_HELPERS_HPP