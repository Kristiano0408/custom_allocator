#include "internal/malloc_small_helpers.hpp"
#include "internal/allocator_config.hpp"
#include <limits>
#include <bit>
#include <bitset>
#include <sys/mman.h>
using namespace allocator::small;

uint64_t arena_count = 0;

uint64_t alloc_active_slab = 0;
uint64_t alloc_active_free_block = 0;
uint64_t alloc_partial_free_block = 0;
uint64_t alloc_partial_free_space = 0;
uint64_t alloc_new_slab = 0;    
uint64_t alloc_new_arena = 0;
uint64_t alloc_cross_free_block = 0;
uint64_t alloc_cross_free_space = 0;

allocator::small::Arena_cache g_arena_cache{};
allocator::small::Arena_cache g_arena_cache_tcache{};

uint64_t get_arena_count() {
    return arena_count;
}

uint64_t get_alloc_active_slab() {
    return alloc_active_slab;
}

uint64_t get_alloc_active_free_block() {
    return alloc_active_free_block;
}

uint64_t get_alloc_partial_free_block() {
    return alloc_partial_free_block;
}

uint64_t get_alloc_partial_free_space() {
    return alloc_partial_free_space;
}

uint64_t get_alloc_new_slab() {
    return alloc_new_slab;
}

uint64_t get_alloc_new_arena() {
    return alloc_new_arena;
}

uint64_t get_alloc_cross_free_block() {
    return alloc_cross_free_block;
}

uint64_t get_alloc_cross_free_space() {
    return alloc_cross_free_space;
}

void* initialize_arena() {
    arena_count++;
    // mappa ARENA_SIZE + una pagina di guardia
    #ifdef DEBUG_ALLOCATOR
        size_t map_size = allocator::small::ARENA_SIZE + PAGE_SIZE;
    #else
        size_t map_size = allocator::small::ARENA_SIZE;
    #endif

    void* region = mmap(nullptr, map_size, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (region == MAP_FAILED) return nullptr;

    // l'ultima pagina diventa inaccessibile: qualunque scrittura lì SEGFAULTA subito
    #ifdef DEBUG_ALLOCATOR
    void* guard_page = (char*)region + allocator::small::ARENA_SIZE;
    mprotect(guard_page, PAGE_SIZE, PROT_NONE);
    #endif

    return region;


}

void *initialize_arena_tcache() {
    arena_count++;
    // mappa ARENA_SIZE + una pagina di guardia
    #ifdef DEBUG_ALLOCATOR
        size_t map_size = allocator::small::ARENA_SIZE_TCACHE + PAGE_SIZE;
    #else
        size_t map_size = allocator::small::ARENA_SIZE_TCACHE;
    #endif

    void* region = mmap(nullptr, map_size, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (region == MAP_FAILED) return nullptr;

    // l'ultima pagina diventa inaccessibile: qualunque scrittura lì SEGFAULTA subito
    #ifdef DEBUG_ALLOCATOR
    void* guard_page = (char*)region + allocator::small::ARENA_SIZE_TCACHE;
    mprotect(guard_page, PAGE_SIZE, PROT_NONE);
    #endif

    return region;
}


Arena* acquire_arena_for_size_class(Allocator& g_allocator, Arena_list_metadata& arena_metadata, allocator::small::size_class_enum size_class) 
{
    Arena* new_arena = allocator::small::arena_cache_pop();


    if (new_arena == nullptr) 
    {
        void* region = initialize_arena();
        if (size_class <= allocator::small::size_class_enum::Size16384) 
        {
            madvise(region, allocator::small::ARENA_SIZE_TCACHE + sizeof(Arena), MADV_HUGEPAGE);
        }
        if (region == nullptr) return nullptr;
        new_arena = setup_arena(region);         
    } 
    else 
    {
        // Reset leggero (l'arena era già pulita al push)
        new_arena->owner = nullptr;
        new_arena->prev = nullptr;
        new_arena->next = nullptr;
        new_arena->live_slabs = 0;
        new_arena->has_free_space = true;
        new_arena->freespace = new_arena->start;
        new_arena->is_in_partial_arena_list_free_space = false;
        new_arena->index_in_partial_arena_list_free_space = -1;
    }

    // collegamento alla lista (uguale a prima)
    if (arena_metadata.active_arena != nullptr) {
        if (arena_metadata.last_arena) {
            arena_metadata.last_arena->next = new_arena;
            new_arena->prev = arena_metadata.last_arena;
        }
        arena_metadata.last_arena = new_arena;
    } else {
        arena_metadata.first_arena = new_arena;
        arena_metadata.last_arena = new_arena;
    }

 

    arena_metadata.active_arena = new_arena;
    set_partial_arena_free_space(arena_metadata, new_arena);
    g_allocator.small_size.arena_has_free_space_bits |= (1U << static_cast<uint8_t>(size_class));
    return new_arena;
}

Arena* acquire_arena_for_size_class_tcache(Small_tcache& tcache, Arena_list_metadata& arena_metadata, allocator::small::size_class_enum size_class) 
{
    Arena* new_arena = allocator::small::arena_cache_pop_tcache();

    if (new_arena == nullptr) 
    {
        void* region = initialize_arena_tcache();
        if (size_class <= allocator::small::size_class_enum::Size16384) 
        {
            madvise(region, allocator::small::ARENA_SIZE_TCACHE + sizeof(Arena), MADV_HUGEPAGE);
        }
        if (region == nullptr) return nullptr;
        new_arena = setup_arena_tcache(region, tcache);         
    } 
    else 
    {
        // Reset leggero (l'arena era già pulita al push)
        new_arena->owner = &tcache;
        new_arena->prev = nullptr;
        new_arena->next = nullptr;
        new_arena->live_slabs = 0;
        new_arena->has_free_space = true;
        new_arena->freespace = new_arena->start;
        new_arena->is_in_partial_arena_list_free_space = false;
        new_arena->index_in_partial_arena_list_free_space = -1;
    }

    // collegamento alla lista (uguale a prima)
    if (arena_metadata.active_arena != nullptr) {
        if (arena_metadata.last_arena) {
            arena_metadata.last_arena->next = new_arena;
            new_arena->prev = arena_metadata.last_arena;
        }
        arena_metadata.last_arena = new_arena;
    } else {
        arena_metadata.first_arena = new_arena;
        arena_metadata.last_arena = new_arena;
    }

 

    arena_metadata.active_arena = new_arena;
    set_partial_arena_free_space(arena_metadata, new_arena);
    tcache.arena_has_free_space_bits |= (1U << static_cast<uint8_t>(size_class));
    return new_arena;
}

Arena* setup_arena(void* region) 
{
    Arena* arena = (Arena*)region;
    arena->owner = nullptr;
    arena->prev = nullptr;
    arena->next = nullptr;
    arena->live_slabs = 0;
    arena->has_free_space = true;
    arena->start = (void*)((char*)arena + sizeof(Arena));
    arena->freespace = arena->start;
    arena->end = (void*)((char*)arena + allocator::small::ARENA_SIZE);
    arena->is_in_partial_arena_list_free_space = false;
    arena->index_in_partial_arena_list_free_space = -1;

    return arena;

}

Arena* setup_arena_tcache(void* region, Small_tcache& tcache) 
{
    Arena* arena = (Arena*)region;
    arena->owner = &tcache;
    arena->prev = nullptr;
    arena->next = nullptr;
    arena->live_slabs = 0;
    arena->has_free_space = true;
    arena->start = (void*)((char*)arena + sizeof(Arena));
    arena->freespace = arena->start;
    arena->end = (void*)((char*)arena + allocator::small::ARENA_SIZE_TCACHE);
    arena->is_in_partial_arena_list_free_space = false;
    arena->index_in_partial_arena_list_free_space = -1;

    return arena;

}