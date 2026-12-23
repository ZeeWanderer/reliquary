if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    return()
endif()

# An older LLD can link native objects yet reject this Clang's ThinLTO index.
# Probe a real bitcode link before selecting the driver option for our targets.
try_compile(reliquary_lld
    SOURCE_FROM_CONTENT main.cpp "int main() { return 0; }"
    NO_CACHE
    CMAKE_FLAGS "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON"
    LINK_OPTIONS -fuse-ld=lld)
if(reliquary_lld)
    message(STATUS "Using LLD with ThinLTO for Release")
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    # Ninja can link several executables at once. Bound each backend pool.
    add_link_options(-fuse-ld=lld
        "$<$<CONFIG:Release>:LINKER:--thinlto-jobs=4>"
        "$<$<CONFIG:Release>:LINKER:--thinlto-cache-dir=${PROJECT_BINARY_DIR}/thinlto>"
        "$<$<CONFIG:Release>:LINKER:--thinlto-cache-policy=cache_size_bytes=1g>")
else()
    # Some distributions provide LLVM's linker plugin without shipping LLD.
    include(CheckIPOSupported)
    check_ipo_supported(RESULT can_link_ipo LANGUAGES C CXX)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ${can_link_ipo})
    message(STATUS "Using the default linker. Release ThinLTO: ${can_link_ipo}")
endif()
