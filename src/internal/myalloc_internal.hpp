#include <cstdlib>
#include <array>
#include <vector>
#include <array>

#ifdef _WIN32
#include <windows.h>
#else   
#include <sys/mman.h>
#include <unistd.h>
#endif

#include "allocator.hpp"
#include "block.hpp"

uint64_t get_arena_count();

void set_arena_count(uint64_t count);



void* __malloc(size_t size) noexcept;

void __free(void* ptr) noexcept;

