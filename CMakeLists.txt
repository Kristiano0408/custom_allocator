cmake_minimum_required(VERSION 3.20)
project(myalloc LANGUAGES CXX C)

# =============================================================================
# Language standard
# =============================================================================
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# =============================================================================
# Build types
#   Release : -O3 -g   (debug symbols for VTune, assertions disabled)
#   Debug   : -O0 -g   (DEBUG_ALLOCATOR active, guard pages enabled)
#   Bench   : -O3      (no symbols, maximum throughput, no assertions)
# =============================================================================
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(MYALLOC_COMMON_FLAGS
    -Wall
    -Wextra
    -march=native           # enable AVX2/AVX512 for the current machine
)

set(MYALLOC_RELEASE_FLAGS
    -O3
    -g                      # keep symbols for VTune even in Release
    -fno-omit-frame-pointer # required by VTune for accurate call graphs
    -DNDEBUG
)

set(MYALLOC_DEBUG_FLAGS
    -O0
    -g3
    -fno-omit-frame-pointer
    -DDEBUG_ALLOCATOR       # enables guard pages and internal assertions
)

set(MYALLOC_BENCH_FLAGS
    -O3
    -DNDEBUG
    -march=native
)

# =============================================================================
# Static library: myalloc
# =============================================================================
add_library(myalloc STATIC
    src/myalloc_internal.cpp
    src/malloc_small_helpers.cpp
    src/malloc_medium_helpers.cpp
    src/api.cpp
)

target_include_directories(myalloc PUBLIC
    ${CMAKE_SOURCE_DIR}/include     # public headers: myalloc.h, myalloc_attributes.h
    ${CMAKE_SOURCE_DIR}/src
)

target_compile_options(myalloc PRIVATE ${MYALLOC_COMMON_FLAGS})

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(myalloc PRIVATE ${MYALLOC_DEBUG_FLAGS})
elseif(CMAKE_BUILD_TYPE STREQUAL "Bench")
    target_compile_options(myalloc PRIVATE ${MYALLOC_BENCH_FLAGS})
else() # Release (default)
    target_compile_options(myalloc PRIVATE ${MYALLOC_RELEASE_FLAGS})
endif()

# =============================================================================
# Helper macro: apply build-type flags to a target
# =============================================================================
macro(myalloc_set_build_flags target)
    target_compile_options(${target} PRIVATE ${MYALLOC_COMMON_FLAGS})
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        target_compile_options(${target} PRIVATE ${MYALLOC_DEBUG_FLAGS})
    elseif(CMAKE_BUILD_TYPE STREQUAL "Bench")
        target_compile_options(${target} PRIVATE ${MYALLOC_BENCH_FLAGS})
    else()
        target_compile_options(${target} PRIVATE ${MYALLOC_RELEASE_FLAGS})
    endif()
endmacro()

# =============================================================================
# Test executables
# =============================================================================

# --- main benchmark (myalloc vs glibc comparison) ---
add_executable(bench test/test.cpp)
target_link_libraries(bench PRIVATE myalloc)
target_include_directories(bench PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/internal
)
myalloc_set_build_flags(bench)

# --- correctness tests (always debug, guard pages on) ---
add_executable(test_correctness test/test_correctness.cpp)
target_link_libraries(test_correctness PRIVATE myalloc)
target_include_directories(test_correctness PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/internal
)
target_compile_options(test_correctness PRIVATE
    ${MYALLOC_COMMON_FLAGS}
    -O0 -g3 -DDEBUG_ALLOCATOR
)

# --- VTune profiling target (O3 + symbols + frame pointers) ---
add_executable(test_vtune test/test_vtune.cpp)
target_link_libraries(test_vtune PRIVATE myalloc)
target_include_directories(test_vtune PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/internal
)
target_compile_options(test_vtune PRIVATE
    ${MYALLOC_COMMON_FLAGS}
    -O3
    -g
    -fno-omit-frame-pointer
    -DNDEBUG
)

# --- multithread benchmark (myalloc vs glibc, N threads x ~100 MB) ---
# Needs -pthread for std::thread. Bench-style flags (O3, no symbols) for
# maximum throughput; override the build type if you want symbols for VTune.
add_executable(bench_mt test/test_mt.cpp)
target_link_libraries(bench_mt PRIVATE myalloc)
target_include_directories(bench_mt PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/internal
)
target_compile_options(bench_mt PRIVATE ${MYALLOC_COMMON_FLAGS} -pthread)
myalloc_set_build_flags(bench_mt)

# =============================================================================
# Output all binaries to build/bin
# =============================================================================
set_target_properties(bench test_correctness test_vtune bench_mt
    PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
