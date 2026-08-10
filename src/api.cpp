#include "../include/myalloc.h"
#include "../src/internal/myalloc_internal.hpp"
/*
extern "C" {

ALLOCATOR_EXPORT void* malloc(size_t size)
{
    return __malloc(size);
}

ALLOCATOR_EXPORT void free(void* ptr) 
{
    __free(ptr);
}

ALLOCATOR_EXPORT void* calloc(size_t nmemb, size_t size) 
{
    return nullptr;
}   

ALLOCATOR_EXPORT void* realloc(void* ptr, size_t size) 
{
    return nullptr;
}

}
*/