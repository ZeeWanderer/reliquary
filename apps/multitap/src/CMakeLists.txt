add_library(multitap_local STATIC local.cpp)
target_sources(multitap_local PUBLIC FILE_SET CXX_MODULES FILES local.cppm)
target_link_libraries(multitap_local PUBLIC Qt6::Core)
set_target_properties(multitap_local PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

find_package(zydis CONFIG REQUIRED)
add_library(multitap_compatibility STATIC compatibility.cpp)
target_sources(multitap_compatibility PUBLIC FILE_SET CXX_MODULES FILES compatibility.cppm)
target_link_libraries(multitap_compatibility PUBLIC Qt6::Core PRIVATE Zydis::Zydis ${CMAKE_DL_LIBS})
set_target_properties(multitap_compatibility PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_executable(multitap-steam worker.cpp steam.cpp)
target_sources(multitap-steam PRIVATE FILE_SET CXX_MODULES FILES steam.cppm events_p.cppm client_p.cppm roster_p.cppm)
target_link_libraries(multitap-steam PRIVATE multitap_local multitap_compatibility Qt6::Core ${CMAKE_DL_LIBS})
set_target_properties(multitap-steam PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON DEBUG_POSTFIX d)

qt_add_qml_module(multitap_panel STATIC
    URI Multitap.Panel
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Multitap/Panel"
    QML_FILES Main.qml Key.qml KeyCap.qml Glyph.qml Port.qml Socket.qml Directory.qml ScrollGrip.qml
        CompatibilityLight.qml CompatibilityReport.qml
        Invite.qml HostGame.qml Choice.qml DirectoryStatus.qml Legend.qml RosterLine.qml Housing.qml Recess.qml PopupPanel.qml
    SOURCES panel.cpp panel.h connection.cpp launch.cpp faceplate.cpp faceplate.h)
set_source_files_properties(panel.cpp connection.cpp launch.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(multitap_panel PRIVATE multitap_local reliquary_activation Qt6::Concurrent)
target_include_directories(multitap_panel PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(multitap_panel PUBLIC Qt6::Quick Qt6::QuickControls2 Qt6::DBus reliquary_desktopplugin)
target_compile_definitions(multitap_panel PRIVATE MULTITAP_HELPER="$<TARGET_FILE_NAME:multitap-steam>")
add_dependencies(multitap_panel multitap-steam)
qt_add_executable(multitap main.cpp)
qt_add_resources(multitap icon PREFIX "/" BASE "../resources" FILES ../resources/multitap.svg)
target_link_libraries(multitap PRIVATE multitap_panel multitap_panelplugin reliquary_activation Qt6::Svg)
set_source_files_properties(main.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
set_target_properties(multitap PROPERTIES DEBUG_POSTFIX d)
if(BUILD_TESTING)
    add_executable(test-multitap-host worker.cpp steam.cpp)
    target_sources(test-multitap-host PRIVATE FILE_SET CXX_MODULES BASE_DIRS .. FILES
        steam.cppm events_p.cppm roster_p.cppm ../tests/client_p.cppm)
    target_link_libraries(test-multitap-host PRIVATE multitap_local multitap_compatibility Qt6::Core)
    set_target_properties(test-multitap-host PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
    add_executable(test-multitap-compatibility ../tests/compatibility.cpp)
    set_target_properties(test-multitap-compatibility PROPERTIES AUTOMOC OFF CXX_SCAN_FOR_MODULES ON)
    target_link_libraries(test-multitap-compatibility PRIVATE multitap_compatibility)
    add_executable(test-multitap ../tests/window.cpp)
    add_dependencies(test-multitap test-multitap-host)
    target_compile_definitions(test-multitap PRIVATE MULTITAP_TEST_HOST="$<TARGET_FILE_NAME:test-multitap-host>")
    target_link_libraries(test-multitap PRIVATE multitap_panel multitap_panelplugin Qt6::Test)
endif()
