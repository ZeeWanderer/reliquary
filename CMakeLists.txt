cmake_minimum_required(VERSION 3.28)
project(Reliquary VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Qt emits many plain cache, resource and registration units. Scan only
# module file sets and consumers, including moc units that include importers.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_CXX_MODULE_STD OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
foreach(config IN ITEMS RELEASE DEBUG)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${config} "${PROJECT_BINARY_DIR}/bin")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${config} "${PROJECT_BINARY_DIR}/bin")
endforeach()
set(CMAKE_DEBUG_POSTFIX d)

file(GLOB reader_port CONFIGURE_DEPENDS ports/libmupdf/*)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    linux/qt.lock vcpkg.json vcpkg-configuration.json ${reader_port})
file(STRINGS linux/qt.lock qt_version LIMIT_COUNT 1)
find_package(Qt6 ${qt_version} EXACT CONFIG REQUIRED COMPONENTS
    Quick QuickControls2 Network Sql Concurrent ShaderTools DBus Svg)
find_package(Qt6GuiPrivate ${qt_version} EXACT CONFIG REQUIRED)
find_package(libzip CONFIG REQUIRED)
find_package(libmupdf CONFIG REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 ${qt_version} EXACT CONFIG REQUIRED COMPONENTS Test)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
    add_test(NAME stdio COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/stdio.py"
        "$<TARGET_FILE:library-mcp>" "$<TARGET_FILE:tracker-mcp>")
    set_tests_properties(stdio PROPERTIES TIMEOUT 30)
    add_test(NAME linux_build COMMAND bash "${PROJECT_SOURCE_DIR}/tests/configure-linux"
        "${PROJECT_SOURCE_DIR}" "${PROJECT_BINARY_DIR}")
endif()

include(linux/link.cmake)
include(linux/artwork.cmake)
add_subdirectory(shared)
add_subdirectory(apps/library)
add_subdirectory(apps/tracker)
add_subdirectory(apps/multitap)
add_subdirectory(apps/refspec)
include(linux/install.cmake)
