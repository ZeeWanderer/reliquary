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

qt_add_qml_module(reliquary_motion STATIC
    URI Reliquary.Motion
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Reliquary/Motion"
    SOURCES desktop/wheelmotion.cpp desktop/wheelmotion.h)
target_include_directories(reliquary_motion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/desktop")
