add_library(tracker_desktop OBJECT drafts.cpp drafts.h catalogue.cpp gitpanel.cpp gitpanel.h git.cpp desktopinstance.cpp desktopinstance.h account.cpp account.h drawer.cpp drawer.h)
target_sources(tracker_desktop PUBLIC FILE_SET CXX_MODULES FILES git.cppm catalogue.cppm)
target_include_directories(tracker_desktop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tracker_desktop PUBLIC tracker_core reliquary_jobs reliquary_git reliquary_desktopplugin reliquary_activation Qt6::Quick Qt6::QuickControls2
    Qt6::Network Qt6::DBus Qt6::Svg)
qt_add_resources(tracker_desktop artwork PREFIX "/" BASE "../resources" FILES
    ../resources/tracker.svg
    ../resources/stamps/imdb.svg ../resources/stamps/tmdb.svg
    ../resources/stamps/anilist.svg ../resources/stamps/season.svg)

# The MCP server never needs cabinet textures. Share one generated
# resource object between the desktop and its window tests.
add_executable(tracker_tiles materials.cpp)
set_target_properties(tracker_tiles PROPERTIES AUTOMOC OFF AUTOUIC OFF DEBUG_POSTFIX d)
target_link_libraries(tracker_tiles PRIVATE Qt6::Gui)
set(tiles "${CMAKE_CURRENT_BINARY_DIR}/tiles/$<CONFIG>")
add_custom_command(OUTPUT "${tiles}/oak.png" "${tiles}/paper.png" "${tiles}/steel.png" "${tiles}/ink.png" "${tiles}/materials.qrc"
    COMMAND tracker_tiles "${tiles}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/materials.qrc" "${tiles}/materials.qrc"
    DEPENDS tracker_tiles materials.qrc VERBATIM)
reliquary_artwork(tracker_desktop tracker_cabinet "${tiles}/materials.qrc"
    "${tiles}/oak.png" "${tiles}/paper.png" "${tiles}/steel.png" "${tiles}/ink.png")

add_library(tracker_http MODULE mcp/http.cpp mcp/http.h)
target_link_libraries(tracker_http PRIVATE Qt6::Network)
set_target_properties(tracker_http PROPERTIES PREFIX "" OUTPUT_NAME tracker-http)

add_library(tracker_mcp STATIC mcp/server.cpp mcp/schema.cpp mcp/query.cpp mcp/changes.cpp mcp/providers.cpp)
target_sources(tracker_mcp PUBLIC FILE_SET CXX_MODULES FILES mcp/api.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES mcp/service_p.cppm)
target_link_libraries(tracker_mcp PUBLIC tracker_core PRIVATE reliquary_mcp)
target_compile_definitions(tracker_mcp PRIVATE TRACKER_HTTP="$<TARGET_FILE_NAME:tracker_http>")
add_dependencies(tracker_mcp tracker_http)
set_target_properties(tracker_mcp PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_executable(tracker-mcp mcp/main.cpp)
target_link_libraries(tracker-mcp PRIVATE tracker_mcp reliquary_mcp)
set_target_properties(tracker-mcp tracker_http tracker_core PROPERTIES AUTOMOC OFF AUTOUIC OFF)

foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/tracker_desktop_autogen/mocs_compilation_${config}.cpp"
        PROPERTIES CXX_SCAN_FOR_MODULES ON)
endforeach()
set_source_files_properties(commandline.cpp main.cpp mcp/main.cpp account.cpp drawer.cpp drafts.cpp git.cpp gitpanel.cpp desktopinstance.cpp catalogue.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)

reliquary_add_desktop(tracker main.cpp commandline.cpp)
target_sources(tracker PRIVATE FILE_SET CXX_MODULES FILES commandline.cppm)
qt_add_qml_module(tracker URI Tracker.App QML_FILES
    PaperDialog.qml PaperCheck.qml PaperDivider.qml StepKey.qml InkMark.qml ProviderStamp.qml
    GitSheet.qml Preferences.qml PaperMenu.qml PaperItem.qml PaperField.qml PaperText.qml SiteLinks.qml
    Stocks.js Materials.js FinishPicker.qml StockPicker.qml Filing.qml FolderState.qml FolderForm.qml FolderPocket.qml FolderLedger.qml FolderNavigation.qml
    Main.qml Cabinet.qml WindowKeys.qml CrossMark.qml ScrollPane.qml CabinetKey.qml PaperAction.qml CardHint.qml Ink.qml Tray.qml IndexCard.qml CardEditor.qml PartsEditor.qml Compare.qml)
target_link_libraries(tracker PRIVATE tracker_desktop reliquary_mcp)
target_compile_definitions(tracker PRIVATE TRACKER_MCP="$<TARGET_FILE_NAME:tracker-mcp>")
add_dependencies(tracker tracker-mcp)
set_target_properties(tracker-mcp PROPERTIES DEBUG_POSTFIX d)
