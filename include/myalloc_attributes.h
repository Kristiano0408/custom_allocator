#ifndef MALLOC_ATTRIBUTES_H
#define MALLOC_ATTRIBUTES_H


// ===========================================================================================================================================

// compiler detection

// ===========================================================================================================================================

#ifdef _MSC_VER
    #define ALLOCATOR_COMPILER_MSVC 1
#elif defined(__clang__)
    #define ALLOCATOR_COMPILER_CLANG 1
#elif defined(__GNUC__)
    #define ALLOCATOR_COMPILER_GCC 1
#else 
    #define ALLOCATOR_COMPILER_UNKNOWN 1
#endif


// ===========================================================================================================================================

// Os detection

// ===========================================================================================================================================

#if defined(_WIN32) || defined(_WIN64)
    #define ALLOCATOR_OS_WINDOWS 1
#elif defined(__linux__)
    #define ALLOCATOR_OS_LINUX 1
#elif defined(__APPLE__) && defined(__MACH__)
    #define ALLOCATOR_OS_MACOS 1
#else
    #define ALLOCATOR_OS_UNKNOWN 1
#endif


// ===========================================================================================================================================

// Architecture detection (for alignment and page size)

// ===========================================================================================================================================

#if defined(__aarch64__)
    #define PAGE_SIZE_MACRO 65536
#elif defined(__PPC64__)
    #define PAGE_SIZE_MACRO 65536
#else
    #define PAGE_SIZE_MACRO 4096
#endif

// ===========================================================================================================================================

// Attributes for compiler-specific optimizations

// ===========================================================================================================================================

#ifdef ALLOCATOR_COMPILER_MSVC
    #define ALLOCATOR_ALWAYS_INLINE __forceinline
    #define ALLOCATOR_NOINLINE __declspec(noinline)
    #define ALLOCATOR_EXPORT __declspec(dllexport)
    #define ALLOCATOR_RESTRICT        __restrict
    #define ALLOCATOR_MALLOC_ATTR
    #define ALLOCATOR_ALLOC_SIZE(n)
    #define ALLOCATOR_ALLOC_SIZE2(n, m)
    #define ALLOCATOR_WARN_UNUSED _Check_return_
#elif defined(ALLOCATOR_COMPILER_CLANG) || defined(ALLOCATOR_COMPILER_GCC)
    #define ALLOCATOR_ALWAYS_INLINE   __attribute__((always_inline)) inline
    #define ALLOCATOR_NOINLINE        __attribute__((noinline))
    #define ALLOCATOR_EXPORT          __attribute__((visibility("default")))
    #define ALLOCATOR_RESTRICT        __restrict__
    #define ALLOCATOR_MALLOC_ATTR     __attribute__((malloc))
    #define ALLOCATOR_ALLOC_SIZE(n)   __attribute__((alloc_size(n)))
    #define ALLOCATOR_ALLOC_SIZE2(n, m) __attribute__((alloc_size(n, m)))
    #define ALLOCATOR_WARN_UNUSED         __attribute__((warn_unused_result))
#elif defined(_WIN32) || defined(_WIN64)
    #define ALLOCATOR_ALWAYS_INLINE 
    #define ALLOCATOR_NOINLINE
    #ifdef BUILDING_MYALLOC
        #define ALLOCATOR_EXPORT __declspec(dllexport)
    #else
        #define ALLOCATOR_EXPORT __declspec(dllimport)
    #endif
    #define ALLOCATOR_RESTRICT
    #define ALLOCATOR_MALLOC_ATTR
    #define ALLOCATOR_ALLOC_SIZE(n)
    #define ALLOCATOR_ALLOC_SIZE2(n, m)
    #define ALLOCATOR_WARN_UNUSED
#else
    #define ALLOCATOR_ALWAYS_INLINE 
    #define ALLOCATOR_NOINLINE
    #define ALLOCATOR_EXPORT
    #define ALLOCATOR_RESTRICT
    #define ALLOCATOR_MALLOC_ATTR
    #define ALLOCATOR_ALLOC_SIZE(n)
    #define ALLOCATOR_ALLOC_SIZE2(n, m)
    #define ALLOCATOR_WARN_UNUSED
#endif




#endif // MALLOC_ATTRIBUTES_H