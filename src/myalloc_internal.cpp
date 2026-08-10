
#include <cmath>
#include <bit>

#include <bitset>

#include "internal/allocator_config.hpp"
#include "internal/allocator.hpp"
#include "internal/myalloc_internal.hpp"
#include "internal/malloc_small_helpers.hpp"
#include "internal/malloc_big_helpers.hpp"
#include "internal/malloc_medium_helpers.hpp"
#include "internal/tcache.hpp"

static Allocator g_allocator{};
thread_local Tcache g_tcache{};


void* __malloc(size_t size) noexcept
{
    if (size == 0) return nullptr;

    if (size <= allocator::small::MEMORY_THRESHOLD)
    {
        return __malloc_small(g_allocator, g_tcache, size);
    } 
    else if (size <= allocator::medium::MEMORY_THRESHOLD) 
    {
        return __malloc_medium(g_allocator, g_tcache, size);
    } 
    else if (size <= allocator::big::MEMORY_THRESHOLD)
    {
        return __malloc_big(g_allocator, size);
    }
    else
    {
        // using mmap for large allocations
        size_t total_size = size + sizeof(Block_header_big);
        size_t mmap_size = round_up(total_size, PAGE_SIZE);
        void* region = mmap(nullptr, mmap_size, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (region == MAP_FAILED) return nullptr;

        Block_header_big* header = (Block_header_big*)region;
        header->type = allocation_type::MMAP;
        header->mmap_size = mmap_size;
        return (void*)(header + 1);
    }
}


void __free(void* ptr) noexcept
{
    if (ptr == nullptr) return;

    uint8_t raw_type = *((uint8_t*)ptr - 1); // Retrieve the raw allocation type from the header
    allocation_type type = static_cast<allocation_type>(raw_type);

    if (type == allocation_type::MMAP) 
    {
        Block_header_big* header = (Block_header_big*)((char*)ptr - BLOCK_HEADER_BIG_SIZE);
        assert(header->type == allocation_type::MMAP); // Ensure the type is MMAP
        munmap(header, header->mmap_size);
    } 
    else if (type == allocation_type::SMALL) 
    {
        assert(type == allocation_type::SMALL); // Ensure the type is SMALL
        Block_header_small* header = (Block_header_small*)((char*)ptr - BLOCK_HEADER_SMALL_SIZE);
        __free_small(g_allocator, g_tcache, header);
    } 
    else if (type == allocation_type::MEDIUM) 
    {
        assert(type == allocation_type::MEDIUM); // Ensure the type is MEDIUM
        Block_header_medium* header = (Block_header_medium*)((char*)ptr - BLOCK_HEADER_MEDIUM_SIZE);
        __free_medium(g_allocator, g_tcache, header);
    } 
    else if (type == allocation_type::BIG) 
    {
        assert(type == allocation_type::BIG); // Ensure the type is BIG
        Block_header_big* header = (Block_header_big*)((char*)ptr - BLOCK_HEADER_BIG_SIZE);
        __free_big(g_allocator, header);
    } 
    else 
    {
        // Handle unexpected allocation type
        // For safety, we can choose to ignore or log an error
    }

       
}