add_library(crosspoint_game STATIC counterstrike.cpp dota.cpp dota_commands.cpp gamestate.cpp
    cs_integration.cpp dota_integration.cpp)
target_sources(crosspoint_game PUBLIC FILE_SET CXX_MODULES FILES counterstrike.cppm dota.cppm gamestate.cppm)
target_link_libraries(crosspoint_game PUBLIC Qt6::Core)
set_target_properties(crosspoint_game PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_acoustics STATIC acoustics.cpp)
target_sources(crosspoint_acoustics PUBLIC FILE_SET CXX_MODULES FILES acoustics.cppm)
target_link_libraries(crosspoint_acoustics PUBLIC Qt6::Core)
set_target_properties(crosspoint_acoustics PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_audition STATIC audition.cpp audition.h)
target_link_libraries(crosspoint_audition PUBLIC Qt6::Core PRIVATE crosspoint_acoustics reliquary_jobs)
target_include_directories(crosspoint_audition PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(crosspoint_audition PROPERTIES CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_fourier STATIC)
target_sources(crosspoint_fourier PUBLIC FILE_SET CXX_MODULES FILES fourier.cppm)
set_target_properties(crosspoint_fourier PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_voice STATIC voicesettings.cpp voice.cpp)
target_sources(crosspoint_voice PUBLIC FILE_SET CXX_MODULES FILES voice.cppm voicegate.cppm
    PRIVATE FILE_SET internal TYPE CXX_MODULES FILES pitch_p.cppm ambience_p.cppm)
target_link_libraries(crosspoint_voice PUBLIC crosspoint_acoustics PRIVATE crosspoint_fourier)
set_target_properties(crosspoint_voice PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

find_path(LADSPA_INCLUDE_DIR ladspa.h REQUIRED)
add_library(crosspoint_voiceplugin MODULE voiceplugin.cpp)
target_include_directories(crosspoint_voiceplugin PRIVATE "${LADSPA_INCLUDE_DIR}")
target_link_libraries(crosspoint_voiceplugin PRIVATE crosspoint_voice)
set_target_properties(crosspoint_voiceplugin PROPERTIES PREFIX "" OUTPUT_NAME crosspoint-voice DEBUG_POSTFIX d
    AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_aim STATIC aim.cpp)
target_sources(crosspoint_aim PUBLIC FILE_SET CXX_MODULES FILES aim.cppm)
target_link_libraries(crosspoint_aim PUBLIC Qt6::Core)
set_target_properties(crosspoint_aim PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_shortcuts STATIC shortcuts.cpp)
target_sources(crosspoint_shortcuts PUBLIC FILE_SET CXX_MODULES FILES shortcuts.cppm)
target_link_libraries(crosspoint_shortcuts PUBLIC Qt6::Core)
set_target_properties(crosspoint_shortcuts PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_paths STATIC)
target_sources(crosspoint_paths PUBLIC FILE_SET CXX_MODULES FILES paths.cppm)
target_link_libraries(crosspoint_paths PUBLIC Qt6::Core)
set_target_properties(crosspoint_paths PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_profiles STATIC profiles.cpp commandbook.cpp profilepublish.cpp gameplan.cpp variants.cpp backups.cpp panels.cpp presets.cpp macrolibrary.cpp)
target_sources(crosspoint_profiles PUBLIC FILE_SET CXX_MODULES FILES profiles.cppm alerts.cppm lightsync.cppm)
target_link_libraries(crosspoint_profiles PUBLIC crosspoint_paths crosspoint_game crosspoint_acoustics crosspoint_voice)
set_target_properties(crosspoint_profiles PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
target_sources(crosspoint_profiles PRIVATE publication.cpp PUBLIC FILE_SET CXX_MODULES FILES publication.cppm)

add_library(crosspoint_login STATIC login.cpp)
target_sources(crosspoint_login PUBLIC FILE_SET CXX_MODULES FILES login.cppm)
target_link_libraries(crosspoint_login PUBLIC Qt6::Core)
target_compile_definitions(crosspoint_login PRIVATE CROSSPOINT_LAUNCHER="crosspoint$<$<CONFIG:Debug>:d>")
set_target_properties(crosspoint_login PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_session STATIC controller.cpp controller.h standby.cpp notifications.cpp matchhandoff.cpp)
set_source_files_properties(standby.cpp notifications.cpp matchhandoff.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(crosspoint_session PUBLIC Qt6::DBus crosspoint_profiles reliquary_jobs)
set_source_files_properties(controller.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_hardware STATIC hardware.cpp peripheral.cpp logitech.cpp)
target_sources(crosspoint_hardware PUBLIC FILE_SET CXX_MODULES FILES hardware.cppm logitech.cppm)
target_link_libraries(crosspoint_hardware PUBLIC Qt6::Core)
set_target_properties(crosspoint_hardware PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_devices STATIC devices.cpp logitechdevices.cpp connections.cpp link.cpp receivers.cpp)
target_sources(crosspoint_devices PUBLIC FILE_SET CXX_MODULES FILES devices.cppm connections.cppm roster.cppm hid.cppm hidpp.cppm device_names.cppm receivers.cppm firmware.cppm)
target_link_libraries(crosspoint_devices PUBLIC crosspoint_hardware PRIVATE crosspoint_paths)
set_target_properties(crosspoint_devices PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_support STATIC support.cpp)
target_sources(crosspoint_support PUBLIC FILE_SET CXX_MODULES FILES support.cppm)
target_link_libraries(crosspoint_support PUBLIC Qt6::Core PRIVATE crosspoint_devices crosspoint_profiles)
set_target_properties(crosspoint_support PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_effects STATIC effects.cpp gamemode.cpp fnrow.cpp keyframes.cpp animations.cpp animationpreview.cpp visualizer.cpp spectrum.cpp sampler.cpp)
target_sources(crosspoint_effects PUBLIC FILE_SET CXX_MODULES FILES effects.cppm keycontrols.cppm animations.cppm animationpreview.cppm typing.cppm)
target_link_libraries(crosspoint_effects PUBLIC crosspoint_game PRIVATE crosspoint_fourier)
target_link_libraries(crosspoint_profiles PRIVATE crosspoint_effects)
set_target_properties(crosspoint_effects PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)


add_library(crosspoint_assignments STATIC assignments.cpp)
target_sources(crosspoint_assignments PUBLIC FILE_SET CXX_MODULES FILES assignments.cppm mousebuttons.cppm scriptkeys.cppm)
target_link_libraries(crosspoint_assignments PRIVATE crosspoint_effects PUBLIC Qt6::Core)
target_link_libraries(crosspoint_profiles PRIVATE crosspoint_assignments)
set_target_properties(crosspoint_assignments PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_power STATIC power.cpp)
target_sources(crosspoint_power PUBLIC FILE_SET CXX_MODULES FILES power.cppm)
target_link_libraries(crosspoint_power PUBLIC crosspoint_effects)
set_target_properties(crosspoint_power PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

# Parsing a stored plan must not link a stdio client to Wayland.
add_library(crosspoint_idle STATIC idle.cpp)
target_sources(crosspoint_idle PUBLIC FILE_SET CXX_MODULES FILES idle.cppm)
target_link_libraries(crosspoint_idle PUBLIC Qt6::Core)
set_target_properties(crosspoint_idle PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
include("${PROJECT_SOURCE_DIR}/linux/idle.cmake")
target_link_libraries(crosspoint_session PRIVATE crosspoint_power crosspoint_idle crosspoint_devices)

find_path(CROSSPOINT_PROTOZERO_INCLUDE protozero/pbf_reader.hpp REQUIRED)
add_library(crosspoint_ledcheck STATIC ledcheck.cpp)
target_sources(crosspoint_ledcheck PUBLIC FILE_SET CXX_MODULES FILES ledcheck.cppm)
target_link_libraries(crosspoint_ledcheck PUBLIC Qt6::Core PRIVATE reliquary_steamgames)
set_target_properties(crosspoint_ledcheck PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_ledwire STATIC ledwire.cpp)
target_sources(crosspoint_ledwire PUBLIC FILE_SET CXX_MODULES FILES ledwire.cppm)
target_include_directories(crosspoint_ledwire SYSTEM PRIVATE "${CROSSPOINT_PROTOZERO_INCLUDE}")
target_link_libraries(crosspoint_ledwire PUBLIC crosspoint_effects PRIVATE crosspoint_assignments)
set_target_properties(crosspoint_ledwire PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_led MODULE ledserver.cpp)
target_link_libraries(crosspoint_led PRIVATE Qt6::WebSockets crosspoint_ledwire)
set_target_properties(crosspoint_led PROPERTIES PREFIX "" OUTPUT_NAME crosspoint-led DEBUG_POSTFIX d
    AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_gsi MODULE gsi.cpp)
target_link_libraries(crosspoint_gsi PRIVATE Qt6::Network)
set_target_properties(crosspoint_gsi PROPERTIES PREFIX "" OUTPUT_NAME crosspoint-gsi DEBUG_POSTFIX d
    AUTOMOC OFF AUTOUIC OFF)

add_library(crosspoint_portals STATIC portal.cpp portal.h screencast.cpp textoutput.cpp)
target_sources(crosspoint_portals PUBLIC FILE_SET CXX_MODULES FILES portal.cppm screencast.cppm textoutput.cppm)
target_link_libraries(crosspoint_portals PUBLIC Qt6::DBus)
set_target_properties(crosspoint_portals PROPERTIES AUTOMOC ON AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_output STATIC output.cpp hidpp.cpp brightness.cpp onboard.cpp storedlighting.cpp zone.cpp mouse.cpp feed.cpp monitor.cpp dispatch.cpp)
target_compile_definitions(crosspoint_output PRIVATE CROSSPOINT_LED="$<TARGET_FILE_NAME:crosspoint_led>" CROSSPOINT_FEED="$<TARGET_FILE_NAME:crosspoint_gsi>"
    CROSSPOINT_VOICE="$<TARGET_FILE_NAME:crosspoint_voiceplugin>")
add_dependencies(crosspoint_output crosspoint_led crosspoint_gsi crosspoint_voiceplugin)
target_sources(crosspoint_output PUBLIC FILE_SET CXX_MODULES FILES output.cppm zone.cppm mouse.cppm feed.cppm monitor.cppm dispatch.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES packets_p.cppm keycontrols_p.cppm routes_p.cppm scriptplayback_p.cppm press_p.cppm mouse_p.cppm radio_p.cppm)
target_link_libraries(crosspoint_output PUBLIC Qt6::Core crosspoint_assignments crosspoint_profiles crosspoint_devices crosspoint_effects crosspoint_power PRIVATE crosspoint_shortcuts reliquary_sibling reliquary_jobs)
set_target_properties(crosspoint_output PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

# The tray reads charge. The disposable editor owns receiver controls.
add_library(crosspoint_headset STATIC centurion.cpp headset.cpp)
target_sources(crosspoint_headset PUBLIC FILE_SET CXX_MODULES FILES
    centurion.cppm centurion_wire.cppm centurion_link.cppm centurion_io.cppm headset.cppm)
target_link_libraries(crosspoint_headset PUBLIC Qt6::Core PRIVATE crosspoint_devices crosspoint_acoustics)
set_target_properties(crosspoint_headset PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

target_sources(crosspoint_session PRIVATE tray.cpp PRIVATE FILE_SET internals TYPE CXX_MODULES FILES tray.cppm)
set_source_files_properties(tray.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(crosspoint_session PRIVATE crosspoint_headset)

add_library(crosspoint_mixer STATIC mixer.cpp)
target_sources(crosspoint_mixer PUBLIC FILE_SET CXX_MODULES FILES mixer.cppm)
target_link_libraries(crosspoint_mixer PUBLIC Qt6::Core PRIVATE crosspoint_hardware)
set_target_properties(crosspoint_mixer PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_micstream STATIC micstream.cpp)
target_sources(crosspoint_micstream PUBLIC FILE_SET CXX_MODULES FILES micstream.cppm)
target_link_libraries(crosspoint_micstream PUBLIC crosspoint_mixer PRIVATE reliquary_jobs)
set_target_properties(crosspoint_micstream PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_audiolink STATIC audiolink.cpp)
target_sources(crosspoint_audiolink PUBLIC FILE_SET CXX_MODULES FILES audiolink.cppm)
target_link_libraries(crosspoint_audiolink PUBLIC crosspoint_mixer PRIVATE crosspoint_devices)
set_target_properties(crosspoint_audiolink PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_playback STATIC playback.cpp)
target_sources(crosspoint_playback PUBLIC FILE_SET CXX_MODULES FILES playback.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES graph_p.cppm)
target_link_libraries(crosspoint_playback PUBLIC crosspoint_mixer crosspoint_profiles PRIVATE crosspoint_audiolink)
set_target_properties(crosspoint_playback PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
add_library(crosspoint_voiceroute STATIC voiceroute.cpp)
target_sources(crosspoint_voiceroute PUBLIC FILE_SET CXX_MODULES FILES voiceroute.cppm)
target_link_libraries(crosspoint_voiceroute PUBLIC crosspoint_mixer crosspoint_profiles crosspoint_voice PRIVATE crosspoint_audiolink)
set_target_properties(crosspoint_voiceroute PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
target_link_libraries(crosspoint_output PRIVATE crosspoint_playback crosspoint_voiceroute crosspoint_mixer crosspoint_portals
    crosspoint_micstream Qt6::Concurrent)

add_library(crosspoint_catalog STATIC commandimport.cpp catalogscan.cpp catalogstore.cpp catalogprogram.cpp)
target_sources(crosspoint_catalog PUBLIC FILE_SET CXX_MODULES FILES commandimport.cppm catalogscan.cppm catalogstore.cppm)
target_link_libraries(crosspoint_catalog PUBLIC Qt6::Core crosspoint_profiles reliquary_steamgames PRIVATE crosspoint_shortcuts crosspoint_assignments)
set_target_properties(crosspoint_catalog PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_library(crosspoint_scripts STATIC scripts.cpp)
target_sources(crosspoint_scripts PUBLIC FILE_SET CXX_MODULES FILES scripts.cppm)
target_link_libraries(crosspoint_scripts PUBLIC Qt6::Core PRIVATE crosspoint_profiles)
set_target_properties(crosspoint_scripts PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

# Lua belongs exclusively to this single-use worker. Embed the test API so
# moving the binary cannot change which simulation code runs.
find_package(Lua 5.4 EXACT REQUIRED)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS simulation.lua)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/simulation.lua" simulation)
file(CONFIGURE OUTPUT simulation.inc CONTENT "R\"simulation(@simulation@)simulation\"" @ONLY)
add_library(crosspoint_scriptwire STATIC)
target_sources(crosspoint_scriptwire PUBLIC FILE_SET CXX_MODULES FILES scriptwire.cppm)
set_target_properties(crosspoint_scriptwire PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
add_executable(crosspoint-lua luatest.cpp)
target_include_directories(crosspoint-lua PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${LUA_INCLUDE_DIR}")
target_link_libraries(crosspoint-lua PRIVATE crosspoint_scriptwire ${LUA_LIBRARIES})
set_target_properties(crosspoint-lua PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON DEBUG_POSTFIX d)
target_sources(crosspoint_output PRIVATE livescript.cpp PUBLIC FILE_SET CXX_MODULES FILES livescript.cppm)
target_link_libraries(crosspoint_output PUBLIC crosspoint_scripts PRIVATE crosspoint_scriptwire)
target_link_libraries(crosspoint_scripts PUBLIC crosspoint_assignments)
target_compile_definitions(crosspoint_output PRIVATE CROSSPOINT_LUA="$<TARGET_FILE_NAME:crosspoint-lua>")
add_dependencies(crosspoint_output crosspoint-lua)

qt_add_qml_module(crosspoint_editor STATIC
    URI Crosspoint.Editor
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Crosspoint/Editor"
    QML_FILES Main.qml OutputStrip.qml OutputKey.qml Session.qml Navigation.js NavigationKey.qml StateLamps.qml SettingsWindow.qml LedSetup.qml Receivers.qml Diagnostics.qml ToolWindow.qml GuideWindow.qml LightingWindow.qml TitleDrag.qml WindowKeys.qml WindowEdges.qml Fascia.qml Picker.qml GameLibrary.qml ProfileState.qml ProfileVariants.qml ProfileBackups.qml Routing.qml FloatingPanel.qml
        AnimationEditor.qml AnimationTimeline.qml PreviewClock.qml Board.qml Commands.qml CommandBrowser.qml CommandColors.qml GameLighting.qml GameMode.qml FunctionRow.qml Assignments.qml AssignmentSlots.qml AssignmentDrag.qml CommandMenu.qml Choice.qml Patterns.qml EffectTime.qml LightingSync.qml Visualizer.qml SamplerEditor.qml SampleArea.qml ColorMixer.qml ColorBank.qml HexField.qml KeyMount.qml Presets.qml Cap.qml DpiIndicator.qml DpiRail.qml DpiTable.qml DpiTest.qml Emblem.qml Fader.qml ListScroll.qml Headphones.qml ListeningModes.qml HeadsetMix.qml HeadsetPower.qml HeadsetEq.qml SpeakerLevels.qml Equalizer.qml Ink.qml Keyboard.qml KeyColors.qml
        MatchField.qml MatchCursor.qml ActionList.qml LaunchShortcuts.qml MacroEditor.qml MacroTrack.qml MacroText.qml MacroSteps.js MacroLibrary.qml MacroRecorder.qml RecordingPad.qml
        Help.qml HelpTip.qml ProfilePanel.qml PanelLocks.qml KeyboardPower.qml Keys.js KeyboardKey.qml KeyboardControls.qml Lamp.qml MouseShell.qml DeviceStatus.qml SlotDetails.qml StoredLighting.qml Pointer.qml Shell.qml SettingSource.qml Typing.qml Trim.qml Well.qml
        VoiceTest.qml VoiceScope.qml ScriptWindow.qml ScriptAccess.qml
    SOURCES desk.cpp desk.h commandbrowser.cpp commandbrowser.h diagnostics.cpp gamecatalog.cpp gamecatalog.h catalogimage.cpp catalogimage.h storage.cpp reference.cpp trials.cpp games.cpp profilebackups.cpp profileedits.cpp macroedits.cpp shortcutedits.cpp mictest.cpp mictest.h editor.cpp editor.h
        scriptstudio.cpp scriptworkspace.cpp scriptstudio.h)
set_source_files_properties(scriptstudio.cpp scriptworkspace.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
add_library(crosspoint_catalogart STATIC catalogart.cpp)
target_sources(crosspoint_catalogart PUBLIC FILE_SET CXX_MODULES FILES catalogart.cppm)
target_link_libraries(crosspoint_catalogart PUBLIC Qt6::Gui PRIVATE Qt6::Svg)
set_target_properties(crosspoint_catalogart PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)
target_link_libraries(crosspoint_editor PRIVATE crosspoint_portals crosspoint_support crosspoint_ledcheck crosspoint_catalog crosspoint_catalogart crosspoint_scripts reliquary_activation)
add_dependencies(crosspoint_editor crosspoint-lua)
target_compile_definitions(crosspoint_editor PRIVATE CROSSPOINT_LUA="$<TARGET_FILE_NAME:crosspoint-lua>")
set_source_files_properties(editor.cpp desk.cpp commandbrowser.cpp diagnostics.cpp gamecatalog.cpp catalogimage.cpp storage.cpp reference.cpp trials.cpp games.cpp profilebackups.cpp profileedits.cpp macroedits.cpp shortcutedits.cpp mictest.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_include_directories(crosspoint_editor PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(crosspoint_editor PUBLIC reliquary_jobs crosspoint_power crosspoint_idle Qt6::QuickControls2 Qt6::DBus reliquary_desktopplugin
    PRIVATE crosspoint_audition crosspoint_headset crosspoint_aim crosspoint_shortcuts crosspoint_assignments crosspoint_devices crosspoint_mixer crosspoint_micstream crosspoint_effects crosspoint_profiles crosspoint_login reliquary_steamgames Qt6::Network Qt6::Concurrent Qt6::Svg)
qt_add_resources(crosspoint_editor artwork PREFIX "/" BASE "../resources"
    FILES ../resources/crosspoint.svg ../resources/pointer.svg
        ../resources/lua/.luarc.json ../resources/lua/.vscode/extensions.json
        ../resources/lua/library/crosspoint.lua)
reliquary_add_desktop(crosspoint-editor ui.cpp)
target_link_libraries(crosspoint-editor PRIVATE crosspoint_editor crosspoint_editorplugin crosspoint_profiles)

# Commands and long-lived stdio sessions read saved intent without the
# session owner, Qt Quick, device control, or a connection to the desktop.
add_executable(crosspoint-mcp inspectmain.cpp inspection.cpp)
target_sources(crosspoint-mcp PRIVATE FILE_SET CXX_MODULES FILES inspection.cppm inspectfields_p.cppm
    revision_p.cppm batch_p.cppm bindings_p.cppm routing_p.cppm lifecycle_p.cppm archive_p.cppm matches_p.cppm
    owner_p.cppm power_p.cppm preset_p.cppm)
target_link_libraries(crosspoint-mcp PRIVATE crosspoint_support crosspoint_ledcheck crosspoint_profiles crosspoint_assignments crosspoint_devices
    crosspoint_effects crosspoint_power reliquary_mcp)
set_target_properties(crosspoint-mcp PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON DEBUG_POSTFIX d)
add_executable(crosspoint main.cpp)
set_target_properties(crosspoint PROPERTIES AUTOMOC OFF AUTOUIC OFF DEBUG_POSTFIX d)
target_link_libraries(crosspoint PRIVATE crosspoint_session crosspoint_output crosspoint_playback reliquary_resident reliquary_mcp)
add_dependencies(crosspoint crosspoint-editor crosspoint-mcp)
target_compile_definitions(crosspoint-mcp PRIVATE CROSSPOINT_SESSION="$<TARGET_FILE_NAME:crosspoint>")
target_compile_definitions(crosspoint PRIVATE CROSSPOINT_EDITOR="$<TARGET_FILE_NAME:crosspoint-editor>"
    CROSSPOINT_MCP="$<TARGET_FILE_NAME:crosspoint-mcp>")
target_compile_definitions(crosspoint PRIVATE CROSSPOINT_ICON="${PROJECT_SOURCE_DIR}/apps/crosspoint/resources/crosspoint.svg")
set_source_files_properties(main.cpp ui.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
if(BUILD_TESTING)
    add_executable(test-crosspoint-scripts ../tests/scripts.cpp)
    target_link_libraries(test-crosspoint-scripts PRIVATE Qt6::Test crosspoint_scripts crosspoint_profiles)
    set_source_files_properties(../tests/scripts.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-zone ../tests/zone.cpp)
    target_link_libraries(test-crosspoint-zone PRIVATE Qt6::Test crosspoint_output)
    set_source_files_properties(../tests/zone.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-catalogart ../tests/catalogart.cpp)
    target_link_libraries(test-crosspoint-catalogart PRIVATE Qt6::Test crosspoint_catalogart)
    set_source_files_properties(../tests/catalogart.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    foreach(part IN ITEMS commandimport catalogscan catalogstore)
        add_executable(test-crosspoint-${part} ../tests/${part}.cpp)
        target_link_libraries(test-crosspoint-${part} PRIVATE Qt6::Test crosspoint_catalog)
        set_source_files_properties(../tests/${part}.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    endforeach()
    add_executable(test-crosspoint-dota ../tests/dota.cpp)
    target_link_libraries(test-crosspoint-dota PRIVATE Qt6::Test crosspoint_effects crosspoint_profiles)
    set_source_files_properties(../tests/dota.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-mouse ../tests/mouse.cpp)
    target_link_libraries(test-crosspoint-mouse PRIVATE crosspoint_support Qt6::Test crosspoint_output)
    set_source_files_properties(../tests/mouse.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    # Sector writes stay out of the resident until hardware recovery is verified.
    add_executable(test-crosspoint-slottransfer ../tests/slottransfer.cpp)
    target_sources(test-crosspoint-slottransfer PRIVATE FILE_SET CXX_MODULES FILES slottransfer.cppm)
    target_link_libraries(test-crosspoint-slottransfer PRIVATE Qt6::Test crosspoint_output)
    set_source_files_properties(../tests/slottransfer.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-centurion ../tests/centurion.cpp)
    target_link_libraries(test-crosspoint-centurion PRIVATE Qt6::Test crosspoint_headset)
    set_source_files_properties(../tests/centurion.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    # Keep the 0636 transfer offline pending physical recovery checks.
    add_executable(test-crosspoint-eqtransfer ../tests/eqtransfer.cpp)
    target_sources(test-crosspoint-eqtransfer PRIVATE FILE_SET CXX_MODULES FILES centurion_eq.cppm centurion_transfer.cppm)
    target_link_libraries(test-crosspoint-eqtransfer PRIVATE Qt6::Test crosspoint_headset crosspoint_acoustics)
    set_source_files_properties(../tests/eqtransfer.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-notifications ../tests/notifications.cpp)
    # Only the test fixture executes the generated KWin observer in-process.
    target_link_libraries(test-crosspoint-notifications PRIVATE Qt6::Test Qt6::Qml crosspoint_session crosspoint_devices)
    set_source_files_properties(../tests/notifications.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-ledcheck ../tests/ledcheck.cpp)
    target_link_libraries(test-crosspoint-ledcheck PRIVATE Qt6::Test crosspoint_ledcheck)
    set_target_properties(test-crosspoint-ledcheck PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-led ../tests/led.cpp ledserver.cpp)
    target_link_libraries(test-crosspoint-led PRIVATE Qt6::Test Qt6::WebSockets crosspoint_output crosspoint_ledwire)
    set_target_properties(test-crosspoint-led PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-aim ../tests/aim.cpp)
    target_link_libraries(test-crosspoint-aim PRIVATE Qt6::Test crosspoint_aim)
    set_source_files_properties(../tests/aim.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-shortcuts ../tests/shortcuts.cpp)
    target_link_libraries(test-crosspoint-shortcuts PRIVATE Qt6::Test crosspoint_shortcuts crosspoint_output)
    set_source_files_properties(../tests/shortcuts.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-macros ../tests/macrolibrary.cpp)
    target_link_libraries(test-crosspoint-macros PRIVATE Qt6::Test crosspoint_profiles crosspoint_assignments)
    set_source_files_properties(../tests/macrolibrary.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-dispatch ../tests/dispatch.cpp)
    target_link_libraries(test-crosspoint-dispatch PRIVATE Qt6::Test crosspoint_output)
    set_source_files_properties(../tests/dispatch.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-sampler ../tests/sampler.cpp)
    target_link_libraries(test-crosspoint-sampler PRIVATE Qt6::Test crosspoint_effects)
    add_executable(test-crosspoint-screencast ../tests/screencast.cpp)
    target_link_libraries(test-crosspoint-screencast PRIVATE Qt6::Test crosspoint_portals crosspoint_editor)
    add_executable(test-crosspoint-text ../tests/text.cpp)
    target_link_libraries(test-crosspoint-text PRIVATE Qt6::Test Qt6::Quick crosspoint_portals crosspoint_output)
    set_source_files_properties(../tests/text.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    set_source_files_properties(../tests/sampler.cpp ../tests/screencast.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-monitor ../tests/monitor.cpp)
    target_link_libraries(test-crosspoint-monitor PRIVATE crosspoint_output crosspoint_mixer)
    set_source_files_properties(../tests/monitor.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-playback ../tests/playback.cpp)
    target_link_libraries(test-crosspoint-playback PRIVATE crosspoint_playback crosspoint_audition reliquary_jobs)
    set_source_files_properties(../tests/playback.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint-micstream ../tests/micstream.cpp)
    target_link_libraries(test-crosspoint-micstream PRIVATE crosspoint_micstream)
    add_executable(test-crosspoint-voice ../tests/voice.cpp)
    target_include_directories(test-crosspoint-voice PRIVATE "${LADSPA_INCLUDE_DIR}")
    target_link_libraries(test-crosspoint-voice PRIVATE Qt6::Test crosspoint_voice)
    add_executable(test-crosspoint-voiceroute ../tests/voiceroute.cpp)
    target_link_libraries(test-crosspoint-voiceroute PRIVATE crosspoint_voiceroute)
    add_dependencies(test-crosspoint-voice crosspoint_voiceplugin)
    add_dependencies(test-crosspoint-voiceroute crosspoint_voiceplugin)
    set_source_files_properties(../tests/micstream.cpp ../tests/voice.cpp ../tests/voiceroute.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_executable(test-crosspoint ../tests/editor.cpp)
    target_link_libraries(test-crosspoint PRIVATE Qt6::Network crosspoint_output crosspoint_playback crosspoint_mixer crosspoint_headset crosspoint_editor crosspoint_editorplugin Qt6::Test crosspoint_devices crosspoint_session crosspoint_login)
    set_source_files_properties(../tests/editor.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
