# Optional Wayland seat notifications for the headless Crosspoint owner.
find_program(CROSSPOINT_WAYLAND_SCANNER wayland-scanner)
find_path(CROSSPOINT_WAYLAND_INCLUDE wayland-client.h HINTS "$ENV{HOMEBREW_PREFIX}/opt/wayland/include")
find_library(CROSSPOINT_WAYLAND_CLIENT wayland-client HINTS "$ENV{HOMEBREW_PREFIX}/opt/wayland/lib")
find_file(CROSSPOINT_IDLE_XML ext-idle-notify-v1.xml
    HINTS "$ENV{HOMEBREW_PREFIX}/opt/wayland-protocols"
    PATH_SUFFIXES share/wayland-protocols/staging/ext-idle-notify)
if(CROSSPOINT_IDLE_XML)
    file(STRINGS "${CROSSPOINT_IDLE_XML}" input_notification REGEX "get_input_idle_notification")
endif()
if(CROSSPOINT_WAYLAND_SCANNER AND CROSSPOINT_WAYLAND_CLIENT AND CROSSPOINT_WAYLAND_INCLUDE AND input_notification)
    set(header "${CMAKE_CURRENT_BINARY_DIR}/ext-idle-notify-client.h")
    set(protocol "${CMAKE_CURRENT_BINARY_DIR}/ext-idle-notify.c")
    add_custom_command(OUTPUT "${header}" "${protocol}"
        COMMAND "${CROSSPOINT_WAYLAND_SCANNER}" client-header "${CROSSPOINT_IDLE_XML}" "${header}"
        COMMAND "${CROSSPOINT_WAYLAND_SCANNER}" private-code "${CROSSPOINT_IDLE_XML}" "${protocol}"
        DEPENDS "${CROSSPOINT_IDLE_XML}" "${CROSSPOINT_WAYLAND_SCANNER}" VERBATIM)
    target_sources(crosspoint_idle PRIVATE "${header}" "${protocol}")
    target_include_directories(crosspoint_idle PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_include_directories(crosspoint_idle SYSTEM PRIVATE "${CROSSPOINT_WAYLAND_INCLUDE}")
    target_link_libraries(crosspoint_idle PRIVATE "${CROSSPOINT_WAYLAND_CLIENT}")
    target_compile_definitions(crosspoint_idle PRIVATE CROSSPOINT_IDLE)
else()
    message(STATUS "Crosspoint inactivity lighting unavailable (Wayland client, scanner and idle-notify v2 required)")
endif()
