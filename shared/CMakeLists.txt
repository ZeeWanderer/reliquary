add_library(reliquary_jobs STATIC jobs/jobs.cpp jobs/compute.cpp jobs/settings.cpp)
target_sources(reliquary_jobs PUBLIC FILE_SET CXX_MODULES FILES jobs/jobs.cppm jobs/settings.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES jobs/compute_p.cppm)
set_target_properties(reliquary_jobs PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
target_link_libraries(reliquary_jobs PUBLIC Qt6::Core)
target_include_directories(reliquary_jobs SYSTEM PRIVATE "${reliquary_taskflow_headers}")
set_source_files_properties(jobs/compute.cpp PROPERTIES COMPILE_DEFINITIONS QT_NO_KEYWORDS)

# A headless process must never inherit the desktop's link interface.
if("library" IN_LIST apps OR "tracker" IN_LIST apps OR "crosspoint" IN_LIST apps)
    add_library(reliquary_sibling STATIC mcp/sibling.cpp)
    target_sources(reliquary_sibling PUBLIC FILE_SET CXX_MODULES FILES mcp/sibling.cppm)
    target_link_libraries(reliquary_sibling PUBLIC Qt6::Core)
    set_target_properties(reliquary_sibling PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

    add_library(reliquary_mcp STATIC mcp/entry.cpp mcp/stdio.cpp mcp/schema.cpp mcp/retrieval.cpp)
    target_sources(reliquary_mcp
        PUBLIC FILE_SET CXX_MODULES FILES mcp/entry.cppm mcp/stdio.cppm mcp/schema.cppm mcp/retrieval.cppm
        PRIVATE FILE_SET internals TYPE CXX_MODULES FILES mcp/protocol_p.cppm mcp/render_p.cppm)
    target_link_libraries(reliquary_mcp PUBLIC Qt6::Core reliquary_sibling)
    set_target_properties(reliquary_mcp PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
endif()

if("Sql" IN_LIST qt_components)
    add_library(reliquary_sqlite STATIC sqlite/connection.cpp)
    target_sources(reliquary_sqlite PUBLIC FILE_SET CXX_MODULES FILES sqlite/connection.cppm)
    target_link_libraries(reliquary_sqlite PUBLIC Qt6::Sql)
    set_target_properties(reliquary_sqlite PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
endif()

if("tracker" IN_LIST apps OR "refspec" IN_LIST apps)
    add_library(reliquary_git STATIC git/environment.cpp git/command.cpp git/metadata.cpp git/queries.cpp)
    target_sources(reliquary_git PUBLIC FILE_SET CXX_MODULES FILES
        git/environment.cppm git/command.cppm git/metadata.cppm git/queries.cppm)
    target_link_libraries(reliquary_git PUBLIC Qt6::Core)
    set_target_properties(reliquary_git PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
endif()

if("multitap" IN_LIST apps OR "crosspoint" IN_LIST apps)
    add_library(reliquary_steamgames STATIC steam/games.cpp)
    target_sources(reliquary_steamgames PUBLIC FILE_SET CXX_MODULES FILES steam/games.cppm)
    target_link_libraries(reliquary_steamgames PUBLIC Qt6::Core)
    set_target_properties(reliquary_steamgames PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
endif()

if(RELIQUARY_PLASMA)
    add_library(reliquary_instance STATIC desktop/instance.cpp)
    target_sources(reliquary_instance PUBLIC FILE_SET CXX_MODULES FILES desktop/instance.cppm)
    target_link_libraries(reliquary_instance PUBLIC Qt6::DBus)
    set_target_properties(reliquary_instance PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
    add_library(reliquary_activation STATIC desktop/activation.cpp)
    target_sources(reliquary_activation PUBLIC FILE_SET CXX_MODULES FILES desktop/activation.cppm)
    target_link_libraries(reliquary_activation PUBLIC reliquary_instance Qt6::Gui)
    set_target_properties(reliquary_activation PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
    add_library(reliquary_resident STATIC EXCLUDE_FROM_ALL desktop/resident.cpp desktop/resident.h)
    target_include_directories(reliquary_resident PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/desktop")
    target_link_libraries(reliquary_resident PUBLIC reliquary_instance)
    set_source_files_properties(desktop/resident.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()

set(desktop_qml desktop/ScrollSurface.qml desktop/ScrollRail.qml desktop/EdgeScroll.qml desktop/WindowFit.qml
    desktop/LightSpill.qml desktop/ResizeHandle.qml desktop/PopupLoader.qml)
foreach(file IN LISTS desktop_qml)
    get_filename_component(name "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${name}")
endforeach()
set_source_files_properties(desktop/WindowFit.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(reliquary_desktop STATIC
    URI Reliquary.Desktop
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Reliquary/Desktop"
    QML_FILES ${desktop_qml}
    SOURCES desktop/finishpreview.h desktop/shortcuttext.h desktop/wheelmotion.cpp desktop/wheelmotion.h
            desktop/resizedrag.cpp desktop/resizedrag.h
            desktop/sessionsettings.cpp desktop/sessionsettings.h
            desktop/windowchrome.h desktop/windowplacement.cpp desktop/windowplacement.h)
if(reliquary_platform STREQUAL "macos")
    target_sources(reliquary_desktop PRIVATE desktop/cocoachrome.mm)
    set_source_files_properties(desktop/cocoachrome.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_link_libraries(reliquary_desktop PRIVATE "${appkit}")
endif()
target_sources(reliquary_desktop PUBLIC FILE_SET CXX_MODULES FILES desktop/finish.cppm desktop/wheel.cppm desktop/application.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES desktop/placement.cppm desktop/windowchrome.cppm
    PRIVATE desktop/finish.cpp desktop/wheel.cpp desktop/placement.cpp desktop/windowchrome.cpp desktop/application.cpp desktop/close.cpp)
# Scan native module consumers and generated units that include the QML headers.
set_source_files_properties(desktop/finish.cpp desktop/application.cpp desktop/close.cpp desktop/wheel.cpp desktop/wheelmotion.cpp
    desktop/placement.cpp desktop/windowchrome.cpp desktop/windowplacement.cpp desktop/sessionsettings.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/reliquary_desktop_qmltyperegistrations.cpp"
    PROPERTIES CXX_SCAN_FOR_MODULES ON)
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/reliquary_desktop_autogen/mocs_compilation_${config}.cpp"
        PROPERTIES CXX_SCAN_FOR_MODULES ON)
endforeach()
target_link_libraries(reliquary_desktop PUBLIC Qt6::Quick reliquary_jobs)
if(RELIQUARY_PLASMA)
    target_compile_definitions(reliquary_desktop PRIVATE RELIQUARY_PLASMA)
    target_link_libraries(reliquary_desktop PRIVATE Qt6::GuiPrivate Qt6::DBus reliquary_resident reliquary_activation)
endif()
target_include_directories(reliquary_desktop PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/desktop")

# Bake the optional effect only into applications with luminous displays.
function(reliquary_light_spill target)
    set(directory "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/desktop")
    qt_add_shaders(${target} spill PREFIX "/" BASE "${directory}" ${reliquary_shader_targets}
        FILES "${directory}/phosphor.frag")
endfunction()

if(BUILD_TESTING)
    add_executable(test-jobs tests/jobs.cpp)
    set_source_files_properties(tests/jobs.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    target_include_directories(test-jobs PRIVATE desktop)
    target_link_libraries(test-jobs PRIVATE reliquary_desktop Qt6::Test)
    add_test(NAME jobs COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/jobs.py"
        $<TARGET_FILE:test-jobs> "${PROJECT_SOURCE_DIR}/tools/jobs")
    set_tests_properties(jobs PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(TARGET reliquary_sqlite)
        add_executable(test-sqlite tests/sqlite.cpp)
        set_source_files_properties(tests/sqlite.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
        target_link_libraries(test-sqlite PRIVATE reliquary_sqlite Qt6::Test)
        add_test(NAME sqlite COMMAND test-sqlite)
        set_tests_properties(sqlite PROPERTIES TIMEOUT 15)
    endif()
    add_executable(test-close tests/close.cpp)
    set_source_files_properties(tests/close.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    target_link_libraries(test-close PRIVATE reliquary_desktop)
    add_test(NAME close_delivery COMMAND test-close)
    set_tests_properties(close_delivery PROPERTIES TIMEOUT 10 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_executable(test-placement tests/placement.cpp)
    target_include_directories(test-placement PRIVATE desktop)
    target_link_libraries(test-placement PRIVATE reliquary_desktop Qt6::Test)
    add_test(NAME placement COMMAND test-placement)
    set_tests_properties(placement PROPERTIES TIMEOUT 20 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(RELIQUARY_PLASMA)
        add_executable(test-resident tests/resident.cpp)
        target_link_libraries(test-resident PRIVATE reliquary_resident Qt6::Test)
        add_test(NAME resident COMMAND "${DBUS_RUN_SESSION}" -- $<TARGET_FILE:test-resident>)
        set_tests_properties(resident PROPERTIES TIMEOUT 20
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
        find_program(KWIN_WAYLAND kwin_wayland)
    endif()
    if(RELIQUARY_PLASMA AND KWIN_WAYLAND)
        set(virtual_desktop "${CMAKE_CURRENT_SOURCE_DIR}/tests/wayland-session" "${DBUS_RUN_SESSION}" "${KWIN_WAYLAND}")
        add_test(NAME placement_wayland COMMAND ${virtual_desktop} $<TARGET_FILE:test-placement>
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/placement-wayland")
        set_tests_properties(placement_wayland PROPERTIES TIMEOUT 30)
        find_program(BUSCTL busctl)
        if(BUSCTL)
            foreach(app IN LISTS apps)
                set(window_target ${app})
                if(app STREQUAL "crosspoint")
                    set(window_target crosspoint-editor)
                endif()
                add_test(NAME ${app}_close_wayland COMMAND ${virtual_desktop} $<TARGET_FILE:${window_target}>
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/close-wayland")
                set_tests_properties(${app}_close_wayland PROPERTIES TIMEOUT 40 LABELS "integration;graphics")
            endforeach()
        endif()
        if(TARGET Qt6::QXdgDesktopPortalThemePlugin)
            add_executable(test-pickers tests/pickers.cpp)
            set_source_files_properties(tests/pickers.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
            target_link_libraries(test-pickers PRIVATE reliquary_desktop Qt6::DBus Qt6::Test)
            add_test(NAME pickers_wayland COMMAND ${virtual_desktop} $<TARGET_FILE:test-pickers>)
            set_tests_properties(pickers_wayland PROPERTIES TIMEOUT 30)
        endif()
    endif()
endif()
