add_library(multitap_local STATIC local.cpp)
target_sources(multitap_local PUBLIC FILE_SET CXX_MODULES FILES local.cppm)
target_link_libraries(multitap_local PUBLIC Qt6::Core reliquary_steamgames)
set_target_properties(multitap_local PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

find_package(zydis CONFIG REQUIRED)
add_library(multitap_compatibility STATIC compatibility.cpp)
target_sources(multitap_compatibility PUBLIC FILE_SET CXX_MODULES FILES compatibility.cppm)
target_link_libraries(multitap_compatibility PUBLIC Qt6::Core PRIVATE Zydis::Zydis ${CMAKE_DL_LIBS})
set_target_properties(multitap_compatibility PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(multitap_pad STATIC gamepad.cpp)
target_sources(multitap_pad PUBLIC FILE_SET CXX_MODULES FILES gamepad.cppm livepad.cppm actions.cppm nativeinput.cppm)

add_library(multitap_setup STATIC setup.cpp)
target_sources(multitap_setup PUBLIC FILE_SET CXX_MODULES FILES setup.cppm)
target_link_libraries(multitap_setup PUBLIC Qt6::Core)
set_target_properties(multitap_setup PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

# The launch option uses the stock Proton selected by Steam. Keep both
# products independent of Qt, the Steam SDK and external Proton sources.
set(proton "${CMAKE_CURRENT_SOURCE_DIR}/../proton")
add_library(multitap_wine STATIC "${proton}/adapter.cpp")
target_sources(multitap_wine PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${proton}" FILES "${proton}/wine.cppm")
target_link_libraries(multitap_wine PUBLIC multitap_pad)
add_library(multitap-bridge MODULE "${proton}/forward.cpp")
# Proton already loads libstdc++. Some Clang kits otherwise pull in a
# second, static C++ runtime with a newer glibc requirement.
target_link_libraries(multitap-bridge PRIVATE multitap_wine ${CMAKE_DL_LIBS} -l:libstdc++.so.6)
set_target_properties(multitap_pad multitap_wine multitap-bridge PROPERTIES
    POSITION_INDEPENDENT_CODE ON AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
set_target_properties(multitap-bridge PROPERTIES PREFIX "" OUTPUT_NAME lsteamclient
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${PROJECT_BINARY_DIR}/bin/multitap-pad"
    LIBRARY_OUTPUT_DIRECTORY_DEBUG "${PROJECT_BINARY_DIR}/bin/multitap-pad"
    LINK_DEPENDS "${proton}/exports.map" SKIP_BUILD_RPATH YES)
target_link_options(multitap-bridge PRIVATE "LINKER:--version-script=${proton}/exports.map" "LINKER:-z,defs")
set(pad_command "multitap-pad/launch$<$<CONFIG:Debug>:d>")
target_compile_definitions(multitap_setup PRIVATE MULTITAP_LAUNCHER="${pad_command}")
set(pad_launcher "${PROJECT_BINARY_DIR}/bin/${pad_command}")
add_custom_command(OUTPUT "${pad_launcher}"
    COMMAND "${CMAKE_COMMAND}" "-Dbridge=$<TARGET_FILE:multitap-bridge>" "-Dlauncher=${pad_launcher}"
        -P "${proton}/package.cmake"
    DEPENDS multitap-bridge "${proton}/launch.py" "${proton}/package.cmake" VERBATIM)
add_custom_target(multitap-launcher DEPENDS "${pad_launcher}")

add_executable(multitap-steam worker.cpp steam.cpp)
target_sources(multitap-steam PRIVATE FILE_SET CXX_MODULES FILES steam.cppm events_p.cppm interface_p.cppm client_p.cppm roster_p.cppm pads_p.cppm)
# The live route needs XWayland focus information. Keep the ordinary adapter
# available on systems without the optional XCB development package.
find_path(MULTITAP_XCB_INCLUDE xcb/xcb.h HINTS "$ENV{HOMEBREW_PREFIX}/opt/libxcb/include")
find_library(MULTITAP_XCB_LIBRARY xcb HINTS "$ENV{HOMEBREW_PREFIX}/opt/libxcb/lib")
if(MULTITAP_XCB_INCLUDE AND MULTITAP_XCB_LIBRARY)
    add_library(multitap_gamewindow STATIC)
    target_sources(multitap_gamewindow PUBLIC FILE_SET CXX_MODULES FILES gamewindow.cppm)
    set_target_properties(multitap_gamewindow PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
    target_include_directories(multitap_gamewindow SYSTEM PRIVATE "${MULTITAP_XCB_INCLUDE}")
    target_link_libraries(multitap_gamewindow PUBLIC Qt6::Core multitap_pad PRIVATE "${MULTITAP_XCB_LIBRARY}")
    qt_add_resources(multitap-steam controller_probe PREFIX "/pad" BASE "${proton}"
        FILES "${proton}/launch.py" "${proton}/controller.py")
    target_sources(multitap-steam PRIVATE live.cpp PRIVATE FILE_SET CXX_MODULES FILES live_p.cppm first_p.cppm)
    target_compile_definitions(multitap-steam PRIVATE MULTITAP_LIVE_PAD)
    target_link_libraries(multitap-steam PRIVATE multitap_gamewindow)
    if(BUILD_TESTING)
        find_program(MULTITAP_XVFB xvfb-run)
        if(MULTITAP_XVFB)
            add_executable(test-multitap-focus ../tests/focus.cpp)
            set_target_properties(test-multitap-focus PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
            target_include_directories(test-multitap-focus SYSTEM PRIVATE "${MULTITAP_XCB_INCLUDE}")
            target_link_libraries(test-multitap-focus PRIVATE multitap_gamewindow "${MULTITAP_XCB_LIBRARY}")
            add_test(NAME multitap_focus COMMAND "${MULTITAP_XVFB}" -a "$<TARGET_FILE:test-multitap-focus>")
        endif()
    endif()
endif()
target_link_libraries(multitap-steam PRIVATE multitap_pad multitap_setup multitap_local multitap_compatibility Qt6::Core ${CMAKE_DL_LIBS})
set_target_properties(multitap-steam PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON DEBUG_POSTFIX d)

add_library(multitap_control STATIC cli.cpp)
target_sources(multitap_control PUBLIC FILE_SET CXX_MODULES FILES control.cppm)
target_link_libraries(multitap_control PUBLIC Qt6::Core Qt6::DBus PRIVATE multitap_pad multitap_setup)
set_target_properties(multitap_control PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

qt_add_qml_module(multitap_panel STATIC
    URI Multitap.Panel
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Multitap/Panel"
    QML_FILES Main.qml ConsoleDisplay.qml PadMode.qml SettingsWindow.qml ScopeProfile.qml ControllerCheck.qml SteamOrder.qml CaseKey.qml Key.qml KeyCap.qml Glyph.qml Port.qml Socket.qml Directory.qml ScrollGrip.qml
        CompatibilityLight.qml CompatibilityReport.qml
        Invite.qml HostGame.qml Choice.qml DirectoryStatus.qml Legend.qml RosterLine.qml Housing.qml Recess.qml PopupPanel.qml
    SOURCES panel.cpp panel.h sessionpipe.cpp sessionpipe.h control.cpp connection.cpp launch.cpp faceplate.cpp faceplate.h)
set_source_files_properties(panel.cpp sessionpipe.cpp control.cpp connection.cpp launch.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(multitap_panel PRIVATE multitap_setup multitap_control multitap_local reliquary_activation reliquary_jobs)
target_include_directories(multitap_panel PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(multitap_panel PUBLIC Qt6::Quick Qt6::QuickControls2 Qt6::DBus reliquary_desktopplugin)
target_compile_definitions(multitap_panel PRIVATE MULTITAP_HELPER="$<TARGET_FILE_NAME:multitap-steam>")
add_dependencies(multitap_panel multitap-steam multitap-launcher)
reliquary_light_spill(multitap_panel)
reliquary_add_desktop(multitap main.cpp)
qt_add_resources(multitap icon PREFIX "/" BASE "../resources" FILES ../resources/multitap.svg)
target_link_libraries(multitap PRIVATE reliquary_jobs multitap_control multitap_panel multitap_panelplugin reliquary_activation Qt6::Svg)
set_source_files_properties(main.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
if(BUILD_TESTING)
    add_executable(test-multitap-setup ../tests/setup.cpp)
    target_link_libraries(test-multitap-setup PRIVATE multitap_setup)
    set_target_properties(test-multitap-setup PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
    add_executable(test-multitap-pads ../tests/pads.cpp)
    # Keep the XInput state contract out of shipping targets until a
    # supported delivery path has been verified in an ordinary game.
    target_sources(test-multitap-pads PRIVATE FILE_SET CXX_MODULES FILES xinput.cppm)
    target_link_libraries(test-multitap-pads PRIVATE multitap_wine ${CMAKE_DL_LIBS})
    set_target_properties(test-multitap-pads PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
    add_executable(test-multitap-host worker.cpp steam.cpp live.cpp)
    target_compile_definitions(test-multitap-host PRIVATE MULTITAP_LIVE_PAD)
    target_sources(test-multitap-host PRIVATE FILE_SET CXX_MODULES BASE_DIRS .. FILES
        steam.cppm events_p.cppm roster_p.cppm pads_p.cppm ../tests/client_p.cppm ../tests/live_p.cppm first_p.cppm)
    qt_add_resources(test-multitap-host controller_probe_test PREFIX "/pad" BASE "${proton}"
        FILES "${proton}/launch.py" "${proton}/controller.py")
    target_link_libraries(test-multitap-host PRIVATE multitap_pad multitap_setup multitap_local multitap_compatibility Qt6::Core)
    set_target_properties(test-multitap-host PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
    add_executable(test-multitap-compatibility ../tests/compatibility.cpp)
    set_target_properties(test-multitap-compatibility PROPERTIES AUTOMOC OFF CXX_SCAN_FOR_MODULES ON)
    target_link_libraries(test-multitap-compatibility PRIVATE multitap_compatibility)
    add_executable(test-multitap ../tests/window.cpp)
    add_dependencies(test-multitap test-multitap-host)
    target_compile_definitions(test-multitap PRIVATE MULTITAP_TEST_HOST="$<TARGET_FILE_NAME:test-multitap-host>")
    set_source_files_properties(../tests/window.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    target_link_libraries(test-multitap PRIVATE reliquary_jobs multitap_panel multitap_panelplugin Qt6::Test)
endif()
