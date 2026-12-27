set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS vcpkg.json vcpkg-configuration.json)
find_path(reliquary_taskflow_headers NAMES taskflow/taskflow.hpp REQUIRED)
option(RELIQUARY_PLASMA "Use Wayland session placement, portal defaults and D-Bus activation" ON)
# Qt always bakes SPIR-V. The Linux scene graph uses Vulkan.
set(reliquary_shader_targets NOGLSL NOHLSL NOMSL)
if(RELIQUARY_PLASMA)
    # Private Wayland APIs must match the pinned Qt build.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS linux/qt.lock)
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/qt.lock" qt_version LIMIT_COUNT 1)
    set(qt_requirement ${qt_version} EXACT)
else()
    set(qt_requirement 6.10)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/link.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/artwork.cmake")

function(reliquary_configure_desktop app)
    set_target_properties(${app} PROPERTIES DEBUG_POSTFIX d)
endfunction()
