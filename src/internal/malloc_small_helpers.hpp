#ifndef MALLOC_SMALL_HELPERS_HPP
#define MALLOC_SMALL_HELPERS_HPP

#include "allocator_config.hpp"
#include "arena.hpp"
#include "allocator.hpp"
#include "tcache.hpp"
#include <limits>
#include <bit>
#include <bitset>
#include <sys/mman.h>

using namespace allocator::small;

extern uint64_t arena_count;

extern uint64_t alloc_active_slab;
extern uint64_t alloc_active_free_block;
extern uint64_t alloc_partial_free_block;
extern uint64_t alloc_partial_free_space;
extern uint64_t alloc_new_slab;
extern uint64_t alloc_new_arena;
extern uint64_t alloc_cross_free_block;
extern uint64_t alloc_cross_free_space;

extern allocator::small::Arena_cache g_arena_cache;
extern allocator::small::Arena_cache g_arena_cache_tcache;



uint64_t get_arena_count();

uint64_t get_alloc_active_slab();

uint64_t get_alloc_active_free_block();

uint64_t get_alloc_partial_free_block();

uint64_t get_alloc_partial_free_space();

uint64_t get_alloc_new_slab();

uint64_t get_alloc_new_arena();

uint64_t get_alloc_cross_free_block();

uint64_t get_alloc_cross_free_space();

void* initialize_arena();

void* initialize_arena_tcache();

Arena* acquire_arena_for_size_class(Allocator& g_allocator, Arena_list_metadata& arena_metadata, allocator::small::size_class_enum size_class);

Arena* acquire_arena_for_size_class_tcache(Small_tcache& tcache, Arena_list_metadata& arena_metadata, allocator::small::size_class_enum size_class);

Arena* setup_arena(void* region);

Arena* setup_arena_tcache(void* region, Small_tcache& tcache);

namespace allocator::small
{
    ALLOCATOR_ALWAYS_INLINE bool arena_cache_push_tcache(Arena* region)
    {
        if (g_arena_cache_tcache.count >= allocator::small::Arena_cache::CAPACITY) return false;
        g_arena_cache_tcache.slots[g_arena_cache_tcache.count++] = region;
        return true;
    }
    ALLOCATOR_ALWAYS_INLINE bool arena_cache_push(Arena* region) 
    {
        if (g_arena_cache.count >= allocator::small::Arena_cache::CAPACITY) return false;
        g_arena_cache.slots[g_arena_cache.count++] = region;
        return true;
    }

    ALLOCATOR_ALWAYS_INLINE Arena* arena_cache_pop() 
    {
        if (g_arena_cache.count == 0) return nullptr;
        return static_cast<Arena*>(g_arena_cache.slots[--g_arena_cache.count]);
    }
    ALLOCATOR_ALWAYS_INLINE Arena* arena_cache_pop_tcache() 
    {
        if (g_arena_cache_tcache.count == 0) return nullptr;
        return static_cast<Arena*>(g_arena_cache_tcache.slots[--g_arena_cache_tcache.count]);
    }
}



ALLOCATOR_ALWAYS_INLINE allocator::small::size_class_enum get_size_class_small(size_t size) {

    size = size + sizeof(Block_header_small); // Include the size of the block header in the allocation size
    if (size <= MAX_FAST_LOOKUP_SMALL) [[likely]]
        return static_cast<allocator::small::size_class_enum>(Allocator_config::small::size_class_lookup[size]);

    
    const size_t* first = std::begin(allocator::small::CLASS_SIZES);
    const size_t* last  = std::end(allocator::small::CLASS_SIZES);
    const size_t* it = std::lower_bound(first, last, size);
    size_t idx = (it != last) ? (it - first) : (allocator::small::N_CLASSES - 1);
    return static_cast<allocator::small::size_class_enum>(idx);
    
}

ALLOCATOR_ALWAYS_INLINE bool arena_full_or_null(Arena* arena, const Allocation_info& info) 
{
    if (arena == nullptr) return true;
   
    return ((char*)arena->freespace + info.slab_size > (char*)arena->end);
}

ALLOCATOR_ALWAYS_INLINE bool arena_not_has_free_space(Arena* arena, const Allocation_info& info) 
{
    return ((char*)arena->freespace + info.slab_size > (char*)arena->end);
}


ALLOCATOR_ALWAYS_INLINE void set_partial_arena_free_space(Arena_list_metadata& arena_metadata, Arena* arena) 
{
    uint64_t empty_slots = static_cast<uint64_t>(~arena_metadata.partial_arena_free_space_available_bits & 0xFFFFFFFFFFFFFFFF);
    uint64_t empty_slot_index = std::__countr_zero(empty_slots);
    if (empty_slot_index < 64)
    {
        arena_metadata.partial_arena_with_free_space[empty_slot_index] = arena;
        arena_metadata.partial_arena_free_space_available_bits |= (1ULL << empty_slot_index);
        arena->is_in_partial_arena_list_free_space = true;
        arena->index_in_partial_arena_list_free_space = empty_slot_index;
    }
}

ALLOCATOR_ALWAYS_INLINE void remove_partial_arena_free_space(Arena_list_metadata& arena_metadata, Arena* arena) 
{

    int64_t index = arena->index_in_partial_arena_list_free_space;
    if(index < 0 || index >= 64) return; // Invalid index, do nothing
    if (arena_metadata.partial_arena_with_free_space[index] == arena) 
    {
        arena_metadata.partial_arena_with_free_space[index] = nullptr;
        arena_metadata.partial_arena_free_space_available_bits &= static_cast<uint64_t>(~(1ULL << index));
        arena->is_in_partial_arena_list_free_space = false;
        arena->index_in_partial_arena_list_free_space = -1;
    }
    
}


ALLOCATOR_ALWAYS_INLINE Block_header_small* create_block_and_setup(Slab* slab, allocator::small::size_class_enum size_class, const Allocation_info& info) 
{
    Block_header_small* block_header = (Block_header_small*)(slab->current);
    block_header->type = allocation_type::SMALL;
    block_header->size_class_index = static_cast<uint8_t>(size_class);
    block_header->n_block_in_slab = slab->capacity - slab->remaining;

    slab->current = (void*)((char*)slab->current + info.slot_size);
    slab->remaining--;
    slab->allocated_blocks++;
    if (slab->allocated_blocks == 1) {
        slab->arena->live_slabs++;
    }
    slab->free_block_bitmap &= static_cast<uint64_t>(~(1ULL << block_header->n_block_in_slab));

    return block_header;
}

ALLOCATOR_ALWAYS_INLINE Slab* create_slab_in_arena_and_setup(Arena* active_arena, allocator::small::size_class_enum size_class, const Allocation_info& info) 
{
    Slab* new_slab = (Slab*)(active_arena->freespace);
    active_arena->freespace = (void*)((char*)active_arena->freespace + info.slab_size);

    new_slab->arena = active_arena;
    new_slab->start = (void*)((char*)new_slab + info.slab_meta);
    new_slab->current = new_slab->start;
    new_slab->end = (void*)((char*)new_slab + info.slab_size);
    new_slab->capacity = info.n_block_in_slab;
    new_slab->remaining = new_slab->capacity;
    new_slab->size_class = size_class;
    new_slab->allocated_blocks = 0;
    new_slab->is_in_slab_cache = false;
    new_slab->index_in_slab_cache = -1;
    new_slab->next_slab_in_free_list = nullptr; // Initialize the next slab pointer to nullptr

    new_slab->free_block_bitmap = 0; // Initialize bitmap to 0 (no recycled free blocks yet)
    active_arena->has_free_space = (active_arena->freespace < active_arena->end);
   
    return new_slab;
}

ALLOCATOR_ALWAYS_INLINE Slab* slab_from_block(Block_header_small* block, const Allocation_info& info) 
{
    return (Slab*)((char*)block - (block->n_block_in_slab * info.slot_size) - info.slab_meta);
}

// Forward declaration: try_allocate_from_tcache calls allocate_from_tcache,
// which is defined below.
ALLOCATOR_ALWAYS_INLINE void* allocate_from_tcache(Small_tcache& small_tcache, allocator::small::size_class_enum size_class);

ALLOCATOR_ALWAYS_INLINE void* try_allocate_from_tcache(Tcache& tcache, allocator::small::size_class_enum size_class) 
{
    Small_tcache& small_tcache = tcache.small_tcache;
    size_t class_idx = static_cast<size_t>(size_class);
    if (!small_tcache.is_full(Allocator_config::small::info_tcache_small[class_idx].slot_size))
    {
        return allocate_from_tcache(small_tcache, size_class);
    }
    return nullptr; // No cached block available in the tcache
}


ALLOCATOR_ALWAYS_INLINE void* allocate_from_tcache(Small_tcache& small_tcache, allocator::small::size_class_enum size_class) 
{
    size_t class_idx = static_cast<size_t>(size_class);
    Size_class_data& size_class_data = small_tcache.size_class_data[class_idx];
    Slab* active_slab = size_class_data.active_slab;
    const Allocation_info& info = Allocator_config::small::info_tcache_small[class_idx];
    if (active_slab != nullptr && active_slab->remaining > 0)
    {
        
        Block_header_small* block_header = create_block_and_setup(active_slab, static_cast<allocator::small::size_class_enum>(class_idx), info);
        block_header->is_in_tcache = true;
        small_tcache.cached_bytes += info.slot_size;
        return (void*)(block_header + 1);
    }
    Slab_cache_free_block& slab_cache = size_class_data.slab_cache_free_block;
    uint8_t bitmap_index;
    uint64_t bitmap;
    uint64_t slab_index_in_bitmap;
    uint16_t global_index;
    if(size_class_data.slab_cache_free_block.bitmap_global != 0) 
    {
        bitmap_index = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_global);
        bitmap = size_class_data.slab_cache_free_block.bitmap_array[bitmap_index];
        slab_index_in_bitmap = std::__countr_zero(bitmap);
        global_index = bitmap_index * 64 + slab_index_in_bitmap;
    }
    else
    {
        global_index = 512; // Set to an invalid index if no free slab is found
    }

    if(global_index < 512) 
    {
        Slab* slab =size_class_data.slab_cache_free_block.entries[global_index].slab;
        Arena* arena = slab->arena;
        __builtin_prefetch(arena, 1, 3);
        uint8_t free_block_index = std::__countr_zero(slab->free_block_bitmap);
        if(free_block_index < slab->capacity) 
        {
            slab->free_block_bitmap &= static_cast<uint64_t>(~(1ULL << free_block_index));
            slab->allocated_blocks++;
            Block_header_small* block_header = (Block_header_small*)((char*)slab->start + (free_block_index * info.slot_size));
            small_tcache.cached_bytes += info.slot_size;
            block_header->type = allocation_type::SMALL;
            block_header->size_class_index = class_idx;
            block_header->n_block_in_slab = free_block_index;
            block_header->is_in_tcache = true;

            if(slab->allocated_blocks == 1)
            {
                arena->live_slabs++;
            }
            if(slab->allocated_blocks == slab->capacity) 
            {
                slab->is_in_slab_cache = false;
                slab->index_in_slab_cache = -1;
                size_class_data.slab_cache_free_block.entries[global_index].slab = nullptr;
                size_class_data.slab_cache_free_block.entries[global_index].arena = nullptr;
                size_class_data.slab_cache_free_block.bitmap_array[bitmap_index] &= ~(1ULL << slab_index_in_bitmap);

                slab_index_in_bitmap = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_array[bitmap_index]);
                if(slab_index_in_bitmap == 64)
                    size_class_data.slab_cache_free_block.bitmap_global &= ~(1ULL << bitmap_index);
            }

            return (void*)(block_header + 1);
        }
    }
    Arena* active_arena = size_class_data.arena_metadata.active_arena;
    Arena_list_metadata& arena_metadata = size_class_data.arena_metadata;
    if(!arena_full_or_null(active_arena, info)) 
    {
        alloc_new_slab++;
        Slab* new_slab = create_slab_in_arena_and_setup(active_arena, size_class, info);
        if(size_class_data.active_slab == nullptr) 
            size_class_data.active_slab = new_slab; // Update the active slab for this size class
        

        // Now allocate the block from the new slab
        Block_header_small* block_header = create_block_and_setup(new_slab, size_class, info);
        block_header->is_in_tcache = true;
        small_tcache.cached_bytes += info.slot_size;
        return (void*)(block_header + 1);
    }
    else
    {
        uint64_t available_bits = arena_metadata.partial_arena_free_space_available_bits & 0xFFFFFFFFFFFFFFFF;
        uint64_t arena_partial_index = std::__countr_zero(available_bits);
        if (arena_partial_index < 64)
        {
            active_arena = arena_metadata.partial_arena_with_free_space[arena_partial_index];

            if(!arena_not_has_free_space(active_arena, info)) 
            {   
                alloc_partial_free_space++;
                arena_metadata.active_arena = active_arena;
                Slab* new_slab = create_slab_in_arena_and_setup(active_arena, size_class, info);
                size_class_data.active_slab = new_slab; // Update the active slab for this size class

                    // Now allocate the block from the new slab
                Block_header_small* block_header = create_block_and_setup(new_slab, size_class, info);
                block_header->is_in_tcache = true;
                small_tcache.cached_bytes += info.slot_size;
                return (void*)(block_header + 1);
            }
            else
            {
                // The arena in the partial list has no free space, remove it from the list
                remove_partial_arena_free_space(arena_metadata, active_arena);
                if(active_arena == arena_metadata.active_arena) 
                {
                    small_tcache.arena_has_free_space_bits &= static_cast<uint32_t>(~(1ULL << class_idx));
                }
            }

        }
    }
    active_arena = acquire_arena_for_size_class_tcache(small_tcache, arena_metadata, size_class);

    if (active_arena == nullptr) return nullptr; // Failed to acquire a new arena
    Slab* new_slab = create_slab_in_arena_and_setup(active_arena, size_class, info);
    size_class_data.active_slab = new_slab; // Update the active slab for this size class

    Block_header_small* block_header = create_block_and_setup(new_slab, size_class, info);
    block_header->is_in_tcache = true;
    small_tcache.cached_bytes += info.slot_size;

    return (void*)(block_header + 1);

   
}

ALLOCATOR_ALWAYS_INLINE void free_from_tcache(Small_tcache& small_tcache, Block_header_small* block_header) 
{
    const Allocation_info& info = Allocator_config::small::info_tcache_small[block_header->size_class_index];
    const uint8_t idx = block_header->size_class_index;
    

    Slab* slab = slab_from_block(block_header, info);
    Arena* arena = slab->arena;

    Small_tcache* tcache_owner = (Small_tcache*)arena->owner;

    if(tcache_owner != &small_tcache) 
    {
        // The block belongs to a different tcache, handle accordingly
        return;
    }
    else
    {
        Size_class_data& size_class_data = small_tcache.size_class_data[idx];
        small_tcache.cached_bytes -= info.slot_size;
        block_header->is_in_tcache = false;
          __builtin_prefetch(arena, 1, 3);

        slab->free_block_bitmap |= (1ULL << block_header->n_block_in_slab);
        const bool became_empty = (--slab->allocated_blocks == 0);
        if(!became_empty) 
        {
            if(slab != size_class_data.active_slab && !slab->is_in_slab_cache)
            {
            // Add the slab to the slab cache for this size class
                uint8_t bitmap_index;
                uint64_t bitmap;
                uint64_t empty_slots;
                uint8_t empty_slot_index_in_bitmap;
                uint16_t empty_slot_index;
                if(size_class_data.slab_cache_free_block.bitmap_global != 0) 
                {
                    bitmap_index = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_global);
                    if(bitmap_index < 8)
                    {
                        bitmap = size_class_data.slab_cache_free_block.bitmap_array[bitmap_index];
                        empty_slots = static_cast<uint64_t>(~bitmap & 0xFFFFFFFFFFFFFFFF);
                        empty_slot_index_in_bitmap = std::__countr_zero(empty_slots);
                        empty_slot_index = bitmap_index * 64 + empty_slot_index_in_bitmap;
                    }
                    else 
                    {
                        empty_slot_index = 512; // Set to an invalid index if no free slot is found
                    }
                }
                else
                {
                    empty_slot_index = 512; // Set to an invalid index if no free slot is found
                }
                if (empty_slot_index < 512)
                {
                    
                    slab->is_in_slab_cache = true;
                    slab->index_in_slab_cache = static_cast<int8_t>(empty_slot_index);
                    size_class_data.slab_cache_free_block.entries[empty_slot_index].slab = slab;
                    size_class_data.slab_cache_free_block.entries[empty_slot_index].arena = arena;
                    size_class_data.slab_cache_free_block.bitmap_array[bitmap_index] |= (1ULL << empty_slot_index_in_bitmap);

                    uint8_t free_slot_index = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_array[bitmap_index]);
                    if(free_slot_index == 64)
                        size_class_data.slab_cache_free_block.bitmap_global &= ~(1ULL << bitmap_index);
                    
                }
                else
                {
                    // Slab cache is full, add the slab to the free slab list for this size class
                    
                    if(size_class_data.free_slab_list != nullptr)
                    {   
                        if(!slab->is_in_free_list)
                        {
                            slab->is_in_free_list = true;
                            slab->next_slab_in_free_list = size_class_data.free_slab_list;
                            size_class_data.free_slab_list = slab;
                        }
                        
                    }
                    else
                    {
                        size_class_data.free_slab_list = slab;
                        slab->next_slab_in_free_list = nullptr;
                        slab->is_in_free_list = true;
                    }
                }
            }
            return;
        }
        else
        {
            
            arena->live_slabs--;

        }
        
    }

    //to do arena is empty, push it to arena cache

  
}



ALLOCATOR_ALWAYS_INLINE void* __malloc_small(Allocator& allocator, Tcache& tcache, size_t size) noexcept
{
    allocator::small::size_class_enum size_class = get_size_class_small(size);
        
    size_t class_idx = static_cast<size_t>(size_class);

    void* ptr = try_allocate_from_tcache(tcache, size_class);

    if(ptr) return ptr;


    Size_class_data& size_class_data = allocator.small_size.arenas[class_idx];
    Slab* active_slab = size_class_data.active_slab;
    Arena_list_metadata& arena_metadata = size_class_data.arena_metadata;
    Arena* active_arena = arena_metadata.active_arena;
    const auto& info = Allocator_config::small::info[class_idx];
    // 1. Allocate from slab_with_vergin_block if available
    if (active_slab != nullptr and active_slab->remaining > 0) 
    {
        alloc_active_slab++;
        Block_header_small* block_header = create_block_and_setup(active_slab, size_class, info);
        if(active_slab->remaining == 0) 
            size_class_data.active_slab = nullptr;
        return (void*)(block_header + 1);

    }
     //allocate from slab_cache
    uint8_t bitmap_index;
    uint64_t bitmap;
    uint64_t slab_index_in_bitmap;
    uint16_t global_index;
    if(size_class_data.slab_cache_free_block.bitmap_global != 0) 
    {
        bitmap_index = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_global);
        bitmap = size_class_data.slab_cache_free_block.bitmap_array[bitmap_index];
        slab_index_in_bitmap = std::__countr_zero(bitmap);
        global_index = bitmap_index * 64 + slab_index_in_bitmap;
    }
    else
    {
        global_index = 512; // Set to an invalid index if no free slab is found
    }

    if(global_index < 512) 
    {
        alloc_active_slab++;
        Slab* slab =size_class_data.slab_cache_free_block.entries[global_index].slab;
        Arena* arena = slab->arena;
        __builtin_prefetch(arena, 1, 3);
        uint8_t free_block_index = std::__countr_zero(slab->free_block_bitmap);
        if(free_block_index < slab->capacity) 
        {
            slab->free_block_bitmap &= static_cast<uint64_t>(~(1ULL << free_block_index));
            slab->allocated_blocks++;
            Block_header_small* block_header = (Block_header_small*)((char*)slab->start + (free_block_index * info.slot_size));
            block_header->type = allocation_type::SMALL;
            block_header->size_class_index = static_cast<uint8_t>(size_class);
            block_header->n_block_in_slab = free_block_index;

            if(slab->allocated_blocks == 1)
            {
                arena->live_slabs++;
            }
            if(slab->allocated_blocks == slab->capacity) 
            {
                slab->is_in_slab_cache = false;
                slab->index_in_slab_cache = -1;
                size_class_data.slab_cache_free_block.entries[global_index].slab = nullptr;
                size_class_data.slab_cache_free_block.entries[global_index].arena = nullptr;
                size_class_data.slab_cache_free_block.bitmap_array[bitmap_index] &= ~(1ULL << slab_index_in_bitmap);

                slab_index_in_bitmap = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_array[bitmap_index]);
                if(slab_index_in_bitmap == 64)
                    size_class_data.slab_cache_free_block.bitmap_global &= ~(1ULL << bitmap_index);
            }

            return (void*)(block_header + 1);
        }
        
    }
    if(size_class_data.free_slab_list != nullptr) 
    {
        
        alloc_active_slab++;
        Slab* slab = size_class_data.free_slab_list;
        Arena* arena = slab->arena;
        __builtin_prefetch(arena, 1, 3);

        uint8_t free_block_index = std::__countr_zero(slab->free_block_bitmap);
        if(free_block_index < slab->capacity)
        {
            slab->free_block_bitmap &= static_cast<uint64_t>(~(1ULL << free_block_index));
            slab->allocated_blocks++;
            
            
            if(slab->allocated_blocks == 1)
            {
                arena->live_slabs++;
            }
            if(slab->allocated_blocks == slab->capacity) 
            {   

                size_class_data.free_slab_list = slab->next_slab_in_free_list;
                slab->next_slab_in_free_list = nullptr;
                slab->is_in_free_list = false;

            }
            Block_header_small* block_header = (Block_header_small*)((char*)slab->start + (free_block_index * info.slot_size));
            block_header->type = allocation_type::SMALL;
            block_header->size_class_index = static_cast<uint8_t>(size_class);
            block_header->n_block_in_slab = free_block_index;
            return (void*)(block_header + 1);
        }
        else
        {
            size_class_data.free_slab_list = slab->next_slab_in_free_list;
            slab->next_slab_in_free_list = nullptr;
            slab->is_in_free_list = false;
        }
    }


    if(!arena_full_or_null(active_arena, info)) 
    {
        alloc_new_slab++;
        Slab* new_slab = create_slab_in_arena_and_setup(active_arena, size_class, info);
        if(size_class_data.active_slab == nullptr) 
            size_class_data.active_slab = new_slab; // Update the active slab for this size class
        

        // Now allocate the block from the new slab
        Block_header_small* block_header = create_block_and_setup(new_slab, size_class, info);
        return (void*)(block_header + 1);
    }
    else
    {
        uint64_t available_bits = arena_metadata.partial_arena_free_space_available_bits & 0xFFFFFFFFFFFFFFFF;
        uint64_t arena_partial_index = std::__countr_zero(available_bits);
        if (arena_partial_index < 64)
        {
            active_arena = arena_metadata.partial_arena_with_free_space[arena_partial_index];

            if(!arena_not_has_free_space(active_arena, info)) 
            {   
                alloc_partial_free_space++;
                arena_metadata.active_arena = active_arena;
                Slab* new_slab = create_slab_in_arena_and_setup(active_arena, size_class, info);
                size_class_data.active_slab = new_slab; // Update the active slab for this size class

                    // Now allocate the block from the new slab
                Block_header_small* block_header = create_block_and_setup(new_slab, size_class, info);
                return (void*)(block_header + 1);
            }
            else
            {
                // The arena in the partial list has no free space, remove it from the list
                remove_partial_arena_free_space(arena_metadata, active_arena);
                if(active_arena == arena_metadata.active_arena) 
                {
                    allocator.small_size.arena_has_free_space_bits &= static_cast<uint32_t>(~(1ULL << class_idx));
                }
            }

        }
            

    }
        
    //try to find the next size class with available free space
    uint32_t available_bits = allocator.small_size.arena_has_free_space_bits & (static_cast<uint32_t>(~((1U << class_idx) - 1)));
    uint8_t next_class_idx = std::__countr_zero(available_bits);
    if(next_class_idx < allocator::small::N_CLASSES)
    {
        Arena_list_metadata& next_meta = allocator.small_size.arenas[next_class_idx].arena_metadata;
        Allocation_info next_info = Allocator_config::small::info[next_class_idx];
        Arena* next_arena = next_meta.active_arena;
        if (next_arena != nullptr && !arena_not_has_free_space(next_arena, next_info)) {
            alloc_cross_free_space++;
            Slab* new_slab = create_slab_in_arena_and_setup(next_arena, static_cast<allocator::small::size_class_enum>(next_class_idx), next_info);
            allocator.small_size.arenas[next_class_idx].active_slab = new_slab; // Update the active slab for this size class

          
            

            if(arena_not_has_free_space(next_arena, next_info) && next_arena->is_in_partial_arena_list_free_space) 
            {
                remove_partial_arena_free_space(next_meta, next_arena);
                if(next_arena == next_meta.active_arena) 
                {
                        allocator.small_size.arena_has_free_space_bits &= static_cast<uint32_t>(~(1ULL << next_class_idx));
                }
            }
            Block_header_small* block_header = create_block_and_setup(new_slab, static_cast<allocator::small::size_class_enum>(next_class_idx), next_info);
            return (void*)(block_header + 1);
        }
        
    }
    alloc_new_arena++;
    active_arena = acquire_arena_for_size_class(allocator, arena_metadata, size_class);
    if (active_arena == nullptr) return nullptr; // Failed to acquire a new arena
    Slab* new_slab = create_slab_in_arena_and_setup(active_arena, size_class, info);
    allocator.small_size.arenas[class_idx].active_slab = new_slab; // Update the active slab for this size class

    Block_header_small* block_header = create_block_and_setup(new_slab, size_class, info);
    return (void*)(block_header + 1);
    
}

ALLOCATOR_ALWAYS_INLINE void __free_small(Allocator& allocator, Tcache& tcache, Block_header_small* header) noexcept
{
    

    if(header->is_in_tcache) 
    {
        free_from_tcache(tcache.small_tcache, header);
        return;
    }
    uint8_t idx = header->size_class_index;
    uint8_t block_index = header->n_block_in_slab;
    const auto& info = Allocator_config::small::info[idx];
    Size_class_data& size_class_data = allocator.small_size.arenas[idx];
    Arena_list_metadata& arena_metadata = size_class_data.arena_metadata;

        
    Slab* slab = slab_from_block(header, info);
    Arena* arena = slab->arena;
    if (arena == nullptr) return; // Safety check

    // 1. Update slab first
    slab->free_block_bitmap |= (1ULL << block_index);
    const bool became_empty = (--slab->allocated_blocks == 0);

    if(!became_empty) 
    {
         if(slab != size_class_data.active_slab && !slab->is_in_slab_cache)
        {
        // Add the slab to the slab cache for this size class
            uint8_t bitmap_index;
            uint64_t bitmap;
            uint64_t empty_slots;
            uint8_t empty_slot_index_in_bitmap;
            uint16_t empty_slot_index;
            if(size_class_data.slab_cache_free_block.bitmap_global != 0) 
            {
                bitmap_index = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_global);
                if(bitmap_index < 8)
                {
                    bitmap = size_class_data.slab_cache_free_block.bitmap_array[bitmap_index];
                    empty_slots = static_cast<uint64_t>(~bitmap & 0xFFFFFFFFFFFFFFFF);
                    empty_slot_index_in_bitmap = std::__countr_zero(empty_slots);
                    empty_slot_index = bitmap_index * 64 + empty_slot_index_in_bitmap;
                }
                else 
                {
                    empty_slot_index = 512; // Set to an invalid index if no free slot is found
                }
            }
            else
            {
                empty_slot_index = 512; // Set to an invalid index if no free slot is found
            }
            if (empty_slot_index < 512)
            {
                
                slab->is_in_slab_cache = true;
                slab->index_in_slab_cache = static_cast<int8_t>(empty_slot_index);
                allocator.small_size.arenas[idx].slab_cache_free_block.entries[empty_slot_index].slab = slab;
                allocator.small_size.arenas[idx].slab_cache_free_block.entries[empty_slot_index].arena = arena;
                allocator.small_size.arenas[idx].slab_cache_free_block.bitmap_array[bitmap_index] |= (1ULL << empty_slot_index_in_bitmap);

                uint8_t free_slot_index = std::__countr_zero(size_class_data.slab_cache_free_block.bitmap_array[bitmap_index]);
                if(free_slot_index == 64)
                    size_class_data.slab_cache_free_block.bitmap_global &= ~(1ULL << bitmap_index);
                
            }
            else
            {
                // Slab cache is full, add the slab to the free slab list for this size class
                
                if(size_class_data.free_slab_list != nullptr)
                {   
                    if(!slab->is_in_free_list)
                    {
                        slab->is_in_free_list = true;
                        slab->next_slab_in_free_list = size_class_data.free_slab_list;
                        size_class_data.free_slab_list = slab;
                    }
                    
                }
                else
                {
                    size_class_data.free_slab_list = slab;
                    slab->next_slab_in_free_list = nullptr;
                    slab->is_in_free_list = true;
                }
            }
        }
        return;
    }
    else
    {
        
        arena->live_slabs--;

    }


    if (arena->live_slabs == 0) 
    {
        // Unlink dell'active_slab se apparteneva a quest'arena
        if (size_class_data.active_slab != nullptr && size_class_data.active_slab->arena == arena) {
            size_class_data.active_slab = nullptr;
        }

        auto& cache = size_class_data.slab_cache_free_block;
        for (int i = 0; i < 8; ++i)
        {
            uint64_t bitmap = cache.bitmap_array[i];

            while (bitmap)
            {
                uint8_t bit = std::__countr_zero(bitmap);
                uint16_t index = i * 64 + bit;

                if (cache.entries[index].arena == arena)
                {
                    Slab* slab = cache.entries[index].slab;

                    slab->is_in_slab_cache = false;
                    slab->index_in_slab_cache = -1;

                    cache.entries[index].slab = nullptr;
                    cache.entries[index].arena = nullptr;

                    cache.bitmap_array[i] &= ~(1ULL << bit);
                }

                bitmap &= bitmap - 1; // rimuove il bit appena processato
            }

            if (cache.bitmap_array[i] == 0)
                cache.bitmap_global &= ~(1ULL << i);
        }
        

        auto& free_list = size_class_data.free_slab_list;
        Slab* current = free_list;
        Slab* prev = nullptr;
        while (current) 
        {
            Slab* next = current->next_slab_in_free_list;
            if(current->arena == arena) 
            {
                current->is_in_free_list = false;
                if (prev) 
                {
                    prev->next_slab_in_free_list = next;
                    
                } 
                else 
                {
                    free_list = next;
                }
            } 
            else 
            {
                prev = current;
            }
            current = next;
            
        }


            // Deallochiamo con munmap solo se NON è l'unica arena rimasta
        if (arena != arena_metadata.first_arena || arena->next != nullptr) 
        {
            if (arena->prev) arena->prev->next = arena->next;
            else arena_metadata.first_arena = arena->next;

            if (arena->next) arena->next->prev = arena->prev;

            if (arena_metadata.last_arena == arena) arena_metadata.last_arena = arena->prev;

            if (arena_metadata.active_arena == arena) 
                arena_metadata.active_arena = arena->next ? arena->next : arena->prev;
                

            if(arena_metadata.last_arena == arena) 
                arena_metadata.last_arena = arena->prev;


            if (arena->is_in_partial_arena_list_free_space) 
            {
                remove_partial_arena_free_space(arena_metadata, arena);
                if(arena == arena_metadata.active_arena) 
                    allocator.small_size.arena_has_free_space_bits &= static_cast<uint32_t>(~(1ULL << idx));
            }
            #ifdef DEBUG_ALLOCATOR
                munmap(arena, allocator::small::ARENA_SIZE + PAGE_SIZE);
            #else

            bool pushed = arena_cache_push(arena);
            if (!pushed)
                munmap(arena, allocator::small::ARENA_SIZE);
            //munmap(arena, allocator::small::ARENA_SIZE);
            #endif
            return;
        }
        else 
        {
            if (arena->is_in_partial_arena_list_free_space)
                remove_partial_arena_free_space(arena_metadata, arena);
                
            arena->has_free_space = true;
            arena->live_slabs = 0;
            arena->freespace = arena->start;
               
            return; 
        }
    }
    else
    {   if (arena_metadata.active_arena == nullptr) 
            arena_metadata.active_arena = arena;

    }
    

}

#endif // MALLOC_SMALL_HELPERS_HPP