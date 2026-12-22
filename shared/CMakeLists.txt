# A headless process must never inherit the desktop's link interface.
add_library(reliquary_mcp STATIC mcp/stdio.cpp mcp/schema.cpp mcp/sibling.cpp)
target_sources(reliquary_mcp
    PUBLIC FILE_SET CXX_MODULES FILES mcp/stdio.cppm mcp/schema.cppm mcp/sibling.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES mcp/protocol_p.cppm)
target_link_libraries(reliquary_mcp PUBLIC Qt6::Core)
set_target_properties(reliquary_mcp PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(reliquary_activation STATIC desktop/activation.cpp)
target_sources(reliquary_activation PUBLIC FILE_SET CXX_MODULES FILES desktop/activation.cppm)
target_link_libraries(reliquary_activation PUBLIC Qt6::DBus)
set_target_properties(reliquary_activation PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

set(desktop_qml desktop/ScrollSurface.qml desktop/ScrollRail.qml desktop/WindowFit.qml)
foreach(file IN LISTS desktop_qml)
    get_filename_component(name "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${name}")
endforeach()
set_source_files_properties(desktop/WindowFit.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(reliquary_desktop STATIC
    URI Reliquary.Desktop
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Reliquary/Desktop"
    QML_FILES ${desktop_qml}
    SOURCES desktop/wheelmotion.cpp desktop/wheelmotion.h)
target_sources(reliquary_desktop PUBLIC FILE_SET CXX_MODULES FILES desktop/wheel.cppm
    PRIVATE desktop/wheel.cpp)
# Only the native code and generated units including wheelmotion.h import the curve.
set_source_files_properties(desktop/wheel.cpp desktop/wheelmotion.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/reliquary_desktop_qmltyperegistrations.cpp"
    PROPERTIES CXX_SCAN_FOR_MODULES ON)
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/reliquary_desktop_autogen/mocs_compilation_${config}.cpp"
        PROPERTIES CXX_SCAN_FOR_MODULES ON)
endforeach()
target_link_libraries(reliquary_desktop PUBLIC Qt6::Quick)
target_include_directories(reliquary_desktop PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/desktop")
