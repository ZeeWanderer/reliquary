add_library(tracker_desktop OBJECT catalogue.cpp gitpanel.cpp gitpanel.h git.cpp desktopinstance.cpp desktopinstance.h account.cpp account.h drawer.cpp drawer.h materials.cpp materials.h)
target_sources(tracker_desktop PUBLIC FILE_SET CXX_MODULES FILES git.cppm catalogue.cppm)
target_include_directories(tracker_desktop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tracker_desktop PUBLIC tracker_core reliquary_motionplugin reliquary_activation Qt6::Quick Qt6::QuickControls2
    Qt6::Network Qt6::Concurrent Qt6::DBus Qt6::Svg)
qt_add_resources(tracker_desktop artwork PREFIX "/" BASE "../resources" FILES ../resources/tracker.svg)

add_library(tracker_http MODULE mcp/http.cpp mcp/http.h)
target_link_libraries(tracker_http PRIVATE Qt6::Network)
set_target_properties(tracker_http PROPERTIES PREFIX "" OUTPUT_NAME tracker-http OUTPUT_NAME_DEBUG trackerd-http
    DEBUG_POSTFIX "")

add_library(tracker_mcp STATIC mcp/server.cpp mcp/schema.cpp mcp/query.cpp mcp/changes.cpp mcp/providers.cpp)
target_sources(tracker_mcp PUBLIC FILE_SET CXX_MODULES FILES mcp/api.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES mcp/service_p.cppm)
target_link_libraries(tracker_mcp PUBLIC tracker_core PRIVATE reliquary_mcp)
target_compile_definitions(tracker_mcp PRIVATE TRACKER_HTTP="$<TARGET_FILE_NAME:tracker_http>")
add_dependencies(tracker_mcp tracker_http)
set_target_properties(tracker_mcp PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(tracker_cli STATIC commandline.cpp commandline.h)
target_link_libraries(tracker_cli PUBLIC tracker_core)
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/tracker_desktop_autogen/mocs_compilation_${config}.cpp"
        PROPERTIES CXX_SCAN_FOR_MODULES ON)
endforeach()
set_source_files_properties(commandline.cpp main.cpp desktop.cpp account.cpp drawer.cpp git.cpp gitpanel.cpp desktopinstance.cpp catalogue.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)

qt_add_executable(tracker_ui desktop.cpp)
qt_add_qml_module(tracker_ui URI Tracker.App QML_FILES
    PaperDialog.qml PaperCheck.qml AniListMark.qml
    GitSheet.qml Preferences.qml PaperMenu.qml PaperItem.qml PaperField.qml PaperText.qml SiteLinks.qml
    Main.qml Cabinet.qml WindowKeys.qml ScrollPane.qml ActionKey.qml CardHint.qml Ink.qml Tray.qml IndexCard.qml CardEditor.qml PartsEditor.qml Compare.qml)
target_link_libraries(tracker_ui PRIVATE tracker_desktop tracker_cli)
set_target_properties(tracker_ui PROPERTIES OUTPUT_NAME tracker-ui OUTPUT_NAME_DEBUG trackerd-ui)

add_executable(tracker main.cpp)
target_link_libraries(tracker PRIVATE tracker_cli tracker_mcp)
target_compile_definitions(tracker PRIVATE TRACKER_DESKTOP="$<TARGET_FILE_NAME:tracker_ui>")
add_dependencies(tracker tracker_ui)
set_target_properties(tracker PROPERTIES DEBUG_POSTFIX d)
set_target_properties(tracker tracker_cli tracker_http tracker_core PROPERTIES AUTOMOC OFF AUTOUIC OFF)
