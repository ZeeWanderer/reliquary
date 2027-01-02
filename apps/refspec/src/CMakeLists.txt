include(../syntax.cmake)
add_library(refspec_git STATIC git.cpp configuration.cpp issues.cpp profiles.cpp history.cpp navigation.cpp comparison.cpp folds.cpp pages.cpp work.cpp status.cpp sync.cpp operations.cpp integration.cpp management.cpp lfs.cpp replay.cpp highlight.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(refspec_git PRIVATE events_macos.cpp)
    find_library(core_services CoreServices REQUIRED)
    find_library(core_foundation CoreFoundation REQUIRED)
    target_link_libraries(refspec_git PRIVATE "${core_services}" "${core_foundation}")
else()
    target_sources(refspec_git PRIVATE events.cpp)
endif()
target_sources(refspec_git PUBLIC FILE_SET CXX_MODULES FILES git.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES process_p.cppm command_p.cppm cache_p.cppm)
target_link_libraries(refspec_git PUBLIC Qt6::Core PRIVATE reliquary_git KF6::SyntaxHighlighting)
set_target_properties(refspec_git PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(refspec_ui OBJECT tools.cpp application.cpp browser.cpp browser.h historymodel.cpp historymodel.h
    repositories.cpp repositories.h pagereader.cpp pagereader.h foldreader.cpp foldreader.h workspace.cpp workspace.h)
target_sources(refspec_ui PRIVATE FILE_SET CXX_MODULES FILES tools.cppm requests.cppm)
# Source archives need neither Git nor an enclosing checkout.
set(refspec_version "${PROJECT_VERSION}")
if(EXISTS "${PROJECT_SOURCE_DIR}/.git")
    execute_process(COMMAND git describe --always --tags --abbrev=10
                    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE refspec_revision
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(refspec_revision MATCHES "^[A-Za-z0-9._+-]+$")
        string(APPEND refspec_version " · ${refspec_revision}")
    endif()
    execute_process(COMMAND git rev-parse --absolute-git-dir
                    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE refspec_git_dir
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(EXISTS "${refspec_git_dir}/HEAD")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${refspec_git_dir}/HEAD")
        file(STRINGS "${refspec_git_dir}/HEAD" refspec_head LIMIT_COUNT 1)
        if(refspec_head MATCHES "^ref: (refs/heads/.+)")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${refspec_git_dir}/${CMAKE_MATCH_1}")
        endif()
    endif()
endif()
target_compile_definitions(refspec_ui PRIVATE REFSPEC_VERSION="${refspec_version}")
target_include_directories(refspec_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(refspec_ui PUBLIC refspec_git reliquary_jobs reliquary_desktopplugin
    Qt6::Quick Qt6::QuickControls2 Qt6::Svg)
set_source_files_properties(tools.cpp application.cpp browser.cpp historymodel.cpp main.cpp repositories.cpp pagereader.cpp foldreader.cpp workspace.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
qt_add_resources(refspec_ui icon PREFIX "/" BASE "../resources" FILES ../resources/refspec.svg)
qt_add_resources(refspec_ui languages PREFIX "/org.kde.syntax-highlighting/syntax-addons"
    BASE "../resources/syntax" FILES ../resources/syntax/likec4.xml ../resources/syntax/daedalus.xml)
qt_add_shaders(refspec_ui indicators PREFIX "/" BASE "../resources" ${reliquary_shader_targets}
    FILES ../resources/indicator.frag)
reliquary_light_spill(refspec_ui)

reliquary_add_desktop(refspec main.cpp)
qt_add_qml_module(refspec URI Refspec.App QML_FILES
    Main.qml RefspecWindow.qml Hotkey.qml ReferencePanel.qml ShortcutList.qml SshIdentities.qml Dashboard.qml Changes.qml History.qml HistoryRow.qml AuthorMark.qml RefBadge.qml PathRow.qml Navigation.qml Tip.qml Hint.qml PopupFrame.qml PreferencesWindow.qml GitSettings.qml CollectionSettings.qml ActionInputs.qml Panel.qml Field.qml Revision.qml
    Commands.js Actions.js HistoryActions.js ActionMenu.qml MenuPanel.qml ActionSheet.qml SyncPanel.qml TransferDisplay.qml CommandBar.qml Editor.qml WorkPage.qml Resolve.qml DiffPane.qml LineDisclosure.qml FoldMark.qml PageReview.qml MediaReview.qml ByteReview.qml DiffBar.qml FileGroup.qml
    Materials.js Indicator.qml IndicatorSettings.qml Rocker.qml Readout.qml Meter.qml RefMark.qml KeySymbol.qml Key.qml KeySeat.qml KeySeparator.qml Picker.qml ChoiceKey.qml Label.qml ScrollWell.qml ScrollGrip.qml MapGrip.qml Rail.qml Divider.qml Legend.qml ToolbarEditor.qml Repositories.qml WorkspaceSets.qml InspectorWindow.qml)
target_link_libraries(refspec PRIVATE refspec_ui)
if(RELIQUARY_PLASMA)
    target_compile_definitions(refspec PRIVATE RELIQUARY_DBUS)
    target_link_libraries(refspec PRIVATE reliquary_activation)
endif()
