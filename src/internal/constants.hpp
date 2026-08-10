#ifndef CONSTANTS_HPP
#define CONSTANTS_HPP

#include <cstdint>
#include <stddef.h>
#include <array>
#include "../../include/myalloc_attributes.h"


// Size classes with ~1.5x step to reduce internal fragmentation for random workloads
// Max waste per class: ~33% instead of ~50% with power-of-2 classes

namespace allocator::small
{
    enum class size_class_enum : uint8_t 
    {
        Size16 = 0,
        Size24 = 1,
        Size32 = 2,
        Size48 = 3,
        Size64 = 4,
        Size96 = 5,
        Size128 = 6,
        Size192 = 7,
        Size256 = 8,
        Size384 = 9,
        Size512 = 10,
        Size768 = 11,
        Size1024 = 12,
        Size1536 = 13,
        Size2048 = 14,
        Size3072 = 15,
        Size4096 = 16,
        Size6144 = 17,
        Size8192 = 18,
        Size12288 = 19,
        Size16384 = 20,
        Count = 21
    };
    
    inline constexpr std::array<size_t, 21> CLASS_SIZES = {
        16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096, 6144, 8192, 12288, 16384};

    inline constexpr size_t MEMORY_THRESHOLD = 16384; // Threshold for small allocations
    inline constexpr uint8_t N_CLASSES = static_cast<uint8_t>(CLASS_SIZES.size()); // Number of small size classes
    inline constexpr size_t MAX_SIZE_TCACHE = 1048576; // Maximum size for tcache allocations

    inline constexpr size_t ARENA_SIZE = 8 * 1024 * 1024; // 8 MB for the arena
    inline constexpr uintptr_t ARENA_MASK = ~(ARENA_SIZE - 1); // Mask for aligning to arena size
    inline constexpr size_t ARENA_SIZE_TCACHE = 256 * 1024; //  256KB for the arena for tcache allocations
    inline constexpr uintptr_t ARENA_MASK_TCACHE = ~(ARENA_SIZE_TCACHE - 1); // Mask for aligning to arena size for tcache allocation
    inline constexpr size_t BLOCK_PER_SLAB_TCACHE = 16; // Number of blocks per slab for tcache allocations
    inline constexpr size_t MIN_BLOCKS_PER_SLAB = 32; // Minimum number of blocks per slab
    inline constexpr size_t MAX_BLOCKS_PER_SLAB = 64; // Maximum number of blocks per slab

}

namespace allocator::medium
{
    enum class size_class_enum : uint8_t
    {
        SizeClass32KB = 0, // 32KB
        SizeClass64KB = 1, // 64KB
        SizeClass96KB = 2, // 96KB
        SizeClass128KB = 3, // 128KB
        SizeClass160KB = 4, // 160KB
        SizeClass192KB = 5, // 192KB
        SizeClass224KB = 6, // 224KB
        SizeClass256KB = 7, // 256KB
        SizeClass288KB = 8, // 288KB
        SizeClass320KB = 9, // 320KB
        SizeClass352KB = 10, // 352KB
        SizeClass384KB = 11, // 384KB
        SizeClass416KB = 12, // 416KB
        SizeClass448KB = 13, // 448KB
        SizeClass480KB = 14, // 480KB
        SizeClass512KB = 15, // 512KB
        SizeClass544KB = 16, // 544KB
        SizeClass576KB = 17, // 576KB
        SizeClass608KB = 18, // 608KB
        SizeClass640KB = 19, // 640KB
        SizeClass672KB = 20, // 672KB
        SizeClass704KB = 21, // 704KB
        SizeClass736KB = 22, // 736KB
        SizeClass768KB = 23, // 768KB
        COUNT = 24
    };

    inline constexpr size_t ARENA_SIZE = 8* 1024 * 1024; // 8 MB for the arena
    //inline constexpr std::array<size_t, 6> CLASS_SIZES = {
    //    32768, 65536, 131072, 262144, 524288, 786432}; // 32KB, 64KB, 128KB, 256KB, 512KB, 768KB
    inline constexpr std::array<size_t, 24> CLASS_SIZES = {
        32768, 65536, 98304, 131072, 163840, 196608, 229376, 262144, 294912, 327680, 360448, 393216, 425984, 458752, 491520, 524288, 557056, 589824, 622592, 655360, 688128, 720896, 753664, 786432};
    

    inline constexpr std::array<uint32_t, 24> UNIT_MASK = {
        0x00000001, 0x00000003, 0x00000007, 0x0000000F, 0x0000001F, 0x0000003F, 0x0000007F, 0x000000FF, 0x000001FF, 0x000003FF, 0x000007FF, 0x00000FFF, 0x00001FFF, 0x00003FFF, 0x00007FFF, 0x0000FFFF, 0x0001FFFF, 0x0003FFFF, 0x0007FFFF, 0x000FFFFF, 0x001FFFFF, 0x003FFFFF, 0x007FFFFF, 0x00FFFFFF}; // Bitmask for each size class

    inline constexpr std::array<uint32_t, 24> UNIT_COUNT = {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24}; // Number of units for each size class

    inline constexpr size_t ALLOCATION_UNIT = 32 * 1024; // 32KB allocation unit
    inline constexpr size_t MEMORY_THRESHOLD = 512 * 1024; // Threshold for medium allocations
    
    inline constexpr size_t MAX_SIZE_TCACHE = 8* 1024 * 1024; // Maximum size for tcache allocations
 
    inline constexpr std::array<size_t, 4> CLASS_SIZES_TCACHE = {32768, 65536, 98304, 131072}; // Size classes for tcache allocations
    inline constexpr uint8_t N_CLASSES = static_cast<uint8_t>(CLASS_SIZES.size()); // Number of medium size classes

}

namespace allocator::big
{
    enum class size_class_enum : uint8_t
    {
        CLASS_0 = 0, // 768KB
        CLASS_1 = 1, // 1MB
        CLASS_2 = 2, // 1.5MB
        CLASS_3 = 3, // 2MB
        CLASS_4 = 4, // 3MB
        CLASS_5 = 5, // 4MB
        CLASS_6 = 6, // 6MB
        CLASS_7 = 7, // 8MB
        COUNT = 8
    };
    
    inline constexpr std::array<size_t, 8> CLASS_SIZES = {
        786432,1048576,1572864 ,2097152, 3145728, 4194304, 6291456, 8388608}; //768KB, 1MB, 1.5MB, 2MB, 3MB, 4MB, 6MB, 8MB

    inline constexpr size_t MAX_BLOCKS = 2048; // Maximum number of blocks for big allocations
      
    inline constexpr uint8_t N_CLASSES = static_cast<uint8_t>(CLASS_SIZES.size()); // Number of big size classes

    inline constexpr size_t MEMORY_THRESHOLD = 8388608; // Threshold for big allocations
}


inline constexpr size_t PAGE_SIZE = PAGE_SIZE_MACRO; // Page size for memory mapping


#endif // CONSTANTS_HPP