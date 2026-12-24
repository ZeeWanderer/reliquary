find_package(libzip CONFIG REQUIRED)
find_package(libmupdf CONFIG REQUIRED)

set(library_source "${CMAKE_CURRENT_SOURCE_DIR}")
# Keep libzip's static zlib private. Otherwise system libpng can bind half
# its inflate calls to the executable and half to the system's libz.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_link_options("LINKER:--exclude-libs,libz.a")
endif()

# KDE can select 22 px for a 24 px request, blurring the book spines.
# Check in the finished PNGs. Only artwork changes need the renderer.
set(library_icon_sizes 16 24 32 48 64 256)
add_executable(render-library-icon EXCLUDE_FROM_ALL tools/render-library-icon.cpp)
target_link_libraries(render-library-icon PRIVATE Qt6::Gui)
add_custom_target(icons
    COMMAND render-library-icon ${library_icon_sizes}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    VERBATIM)

add_subdirectory(src)

if(BUILD_TESTING)
    add_subdirectory(tests/qt_stack)
    add_subdirectory(tests/catalog)
    add_subdirectory(tests/shelf)
    add_subdirectory(tests/mcp)
endif()
