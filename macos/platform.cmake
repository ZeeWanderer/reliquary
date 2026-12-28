# Cocoa uses public Qt APIs. The Linux SDK pin, vcpkg manifest and ELF
# linker flags have no role in a native macOS build.
set(RELIQUARY_PLASMA OFF)
set(reliquary_shader_targets NOGLSL NOHLSL) # Keep Metal source for the Cocoa scene graph.
set(qt_requirement 6.10)
# The packaging fixture can also load this profile on a Linux host.
if(CMAKE_HOST_APPLE)
    enable_language(OBJCXX)
    find_library(appkit AppKit REQUIRED)
endif()
# Headers only, pinned to the same release as the Linux manifest.
include(FetchContent)
FetchContent_Declare(reliquary_taskflow
    URL https://github.com/taskflow/taskflow/archive/refs/tags/v4.1.0.tar.gz
    URL_HASH SHA512=c24a67cea14faa7b22049751eda6a058da81ea6a1d8bb3d753b36472dcb0a8a3a5ec9bfe4a87af1bb62253672a729b1de18d0b63fb7ee1a231baf297387b13ef
    SOURCE_SUBDIR headers-only)
FetchContent_MakeAvailable(reliquary_taskflow)
set(reliquary_taskflow_headers "${reliquary_taskflow_SOURCE_DIR}")
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 18)
    message(FATAL_ERROR "Use LLVM Clang 18+ with clang-scan-deps. Run make configure with Homebrew llvm installed.")
endif()

# A current Clang can still pick an older SDK's libc++ headers.
include(CheckCXXSourceCompiles)
set(stop_token_probe "#include <stop_token>
    int main() { std::stop_source source; return source.get_token().stop_requested(); }")
check_cxx_source_compiles("${stop_token_probe}" has_stop_token)
if(NOT has_stop_token)
    include(CMakePushCheckState)
    cmake_push_check_state()
    string(APPEND CMAKE_REQUIRED_FLAGS " -fexperimental-library")
    check_cxx_source_compiles("${stop_token_probe}" has_experimental_stop_token)
    cmake_pop_check_state()
    if(NOT has_experimental_stop_token)
        message(FATAL_ERROR "Refspec needs libc++ with std::stop_token support. Check LLVM_ROOT and the selected macOS SDK.")
    endif()
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-fexperimental-library>")
    add_link_options("$<$<LINK_LANGUAGE:CXX>:-fexperimental-library>")
endif()

function(reliquary_configure_desktop app)
    set_target_properties(${app} PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME "${bundle_${app}}"
        MACOSX_BUNDLE_BUNDLE_NAME "${bundle_${app}}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.reliquary.${app}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${PROJECT_BINARY_DIR}/bin/Release"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${PROJECT_BINARY_DIR}/bin/Debug")
    set(plist "${PROJECT_SOURCE_DIR}/apps/${app}/resources/Info.plist.in")
    if(EXISTS "${plist}")
        set_target_properties(${app} PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${plist}")
    endif()
    set(art "${PROJECT_SOURCE_DIR}/apps/${app}/resources/${app}.svg")
    if(EXISTS "${art}")
        set(icon "${CMAKE_CURRENT_BINARY_DIR}/${app}.icns")
        set(renderer "${PROJECT_SOURCE_DIR}/tools/icon-macos")
        add_custom_command(OUTPUT "${icon}"
            COMMAND bash "${renderer}" "${art}" "${icon}"
            DEPENDS "${renderer}" "${art}" VERBATIM)
        set_source_files_properties("${icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_sources(${app} PRIVATE "${icon}")
        set_target_properties(${app} PROPERTIES MACOSX_BUNDLE_ICON_FILE "${app}.icns")
    endif()
endfunction()
