add_subdirectory(src)
if(BUILD_TESTING)
    add_test(NAME crosspoint_scripts COMMAND test-crosspoint-scripts)
    add_test(NAME crosspoint_lua COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/simulation.py" "$<TARGET_FILE:crosspoint-lua>")
    set_tests_properties(crosspoint_scripts crosspoint_lua PROPERTIES TIMEOUT 12)
    add_test(NAME crosspoint_zone COMMAND test-crosspoint-zone)
    set_tests_properties(crosspoint_zone PROPERTIES TIMEOUT 10)
    foreach(part IN ITEMS commandimport catalogscan catalogstore catalogart)
        add_test(NAME crosspoint_${part} COMMAND test-crosspoint-${part})
        set_tests_properties(crosspoint_${part} PROPERTIES TIMEOUT 18)
    endforeach()
    add_test(NAME crosspoint_dota COMMAND test-crosspoint-dota)
    set_tests_properties(crosspoint_dota PROPERTIES TIMEOUT 10)
    add_test(NAME crosspoint_mouse COMMAND test-crosspoint-mouse)
    set_tests_properties(crosspoint_mouse PROPERTIES TIMEOUT 10)
    add_test(NAME crosspoint_centurion COMMAND test-crosspoint-centurion)
    add_test(NAME crosspoint_eqtransfer COMMAND test-crosspoint-eqtransfer)
    add_test(NAME crosspoint_slottransfer COMMAND test-crosspoint-slottransfer)
    set_tests_properties(crosspoint_slottransfer PROPERTIES TIMEOUT 10)
    set_tests_properties(crosspoint_centurion crosspoint_eqtransfer PROPERTIES TIMEOUT 10)
    # Independent writable fixtures keep each CLI/MCP workflow bounded
    # even on storage where many small atomic commits take several seconds.
    foreach(part IN ITEMS inspection inspection_profiles inspection_devices)
        add_test(NAME crosspoint_${part} COMMAND Python3::Interpreter -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/inspection.py" "$<TARGET_FILE:crosspoint>" "$<TARGET_FILE:crosspoint-mcp>" ${part})
        set_tests_properties(crosspoint_${part} PROPERTIES TIMEOUT 25)
    endforeach()
    add_test(NAME crosspoint_ledcheck COMMAND test-crosspoint-ledcheck)
    set_tests_properties(crosspoint_ledcheck PROPERTIES TIMEOUT 15)
    add_test(NAME crosspoint_led COMMAND test-crosspoint-led)
    set_tests_properties(crosspoint_led PROPERTIES TIMEOUT 15)
    # Independently time the cases on private buses. The delivery and
    # debounce windows are real, so keep their assertions at full length.
    foreach(part RANGE 0 2)
        add_test(NAME crosspoint_notifications_${part} COMMAND "${DBUS_RUN_SESSION}" sh -c
            [=[export DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"; exec "$@"]=]
            crosspoint-private "$<TARGET_FILE:Python3::Interpreter>" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/qt_cases.py"
            "$<TARGET_FILE:test-crosspoint-notifications>" ${part} 3)
        set_tests_properties(crosspoint_notifications_${part} PROPERTIES ENVIRONMENT "CROSSPOINT_PRIVATE_BUS=1" TIMEOUT 20)
    endforeach()
    add_test(NAME crosspoint_aim COMMAND test-crosspoint-aim)
    set_tests_properties(crosspoint_aim PROPERTIES TIMEOUT 10)
    add_test(NAME crosspoint_shortcuts COMMAND test-crosspoint-shortcuts)
    set_tests_properties(crosspoint_shortcuts PROPERTIES TIMEOUT 18)
    add_test(NAME crosspoint_macros COMMAND test-crosspoint-macros)
    set_tests_properties(crosspoint_macros PROPERTIES TIMEOUT 12)
    add_test(NAME crosspoint_dispatch COMMAND test-crosspoint-dispatch)
    set_tests_properties(crosspoint_dispatch PROPERTIES TIMEOUT 10)
    # Discover the normal-scale cases from the built test executable so a
    # growing set of panels never has to fit in a single process deadline.
    set(editor_tests)
    set(editor_partitions 4)
    math(EXPR last_partition "${editor_partitions} - 1")
    foreach(part RANGE 0 ${last_partition})
        list(APPEND editor_tests crosspoint_editor_${part})
        add_test(NAME crosspoint_editor_${part} COMMAND Python3::Interpreter -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/qt_cases.py" "$<TARGET_FILE:test-crosspoint>" ${part} ${editor_partitions})
    endforeach()
    add_test(NAME crosspoint_fractional COMMAND test-crosspoint
        controls preferences sessionPreferences deviceGuide diagnosticReport keyTravel
        navigationState navigationKeys workspaceSizes inspectorReflow deviceEditors commandScrolling
        panelLocks featureChanges resetAndKeep trayActivation saveActivation saveRecovery saveExit
        colorEditor mixerPalette mixerMouse mixerRecovery keyboardPaint keyColors keyColorOwner internationalKeyboard keyMarquee keyEyedropper
        keySets presetReview presetRecovery typing typingSettings sharedTyping)
    add_test(NAME crosspoint_fractional_lighting COMMAND test-crosspoint
        effectTiming effectMenu choiceTargets faderTargets animationStorage lightingGroup spectrumPanel ripplePanel starlightPanel
        gamePanel dotaPanel gameAccess gameStatusRouting ledSetup commandKeys animationFrameEdits animationPanel animationPlayback lightingOwnership
        visualizerPanel samplerPanel samplerReference lightingSync)
    add_test(NAME crosspoint_fractional_profiles COMMAND test-crosspoint
        gamePicker pickerRows editMatches variantPanel routingReview followGames variantCopyReview backupPanel installedLibrary libraryProfile libraryExit manualLibrary libraryArtwork commandCatalog catalogLists)
    add_test(NAME crosspoint_fractional_devices COMMAND test-crosspoint
        headphonePanel sidetonePanel headsetPowerPanel headsetReconnect headsetEqPanel voicePanel voiceInputPanel
        powerPanel powerRecovery sensitivitySets mouseBanks wheelBindings mouseLayerPanel deviceStatusPanel receiverStatusPanel headsetNoisePanel
        receiverPanel deviceSelection deviceReplug connectionChanges outputRecovery mouseResumePanel mouseRatePanel aimPanel gameModePanel functionRowPanel
        assignmentAccessPanel gameModeAccess mouseRailKeys moveDpiStages mouseControlReview
        savedKeyboards offlinePermissions wheelPanel)
    add_test(NAME crosspoint_fractional_actions COMMAND test-crosspoint
        scriptPanel scriptScrolling scriptMousePanel scriptActivity scriptFiles scriptRecovery assignmentPanel assignmentLockMenu assignmentDrops mouseDrops mouseGameCommands mouseCyclePanel cyclePanel shortcutPanel shortcutChooser macroPanel macroOverlap macroSelection macroScroll
        macroTextPanel macroTextTransfer macroInterruption shortcutInterruption macroLibrarySearch macroLinksPanel macroPicker macroLaunchPanel macroLaunchRecovery)
    add_test(NAME crosspoint_pick_window COMMAND "${DBUS_RUN_SESSION}" -- "$<TARGET_FILE:test-crosspoint>" manualLibrary)
    set_tests_properties(crosspoint_pick_window PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;CROSSPOINT_PICK_FIXTURE=1;ALSOFT_DRIVERS=null"
        FAIL_REGULAR_EXPRESSION "TypeError|ReferenceError|Unable to assign|Binding loop|qrc:/" TIMEOUT 20)
    add_test(NAME crosspoint_lock COMMAND "${DBUS_RUN_SESSION}" sh -c
        [=[export DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"; exec "$1" lockState batteryPower interruptedEditor]=]
        crosspoint-private "$<TARGET_FILE:test-crosspoint>")
    set_tests_properties(crosspoint_lock PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;CROSSPOINT_PRIVATE_BUS=1;ALSOFT_DRIVERS=null" TIMEOUT 20)
    # Keep individual case deadlines independent of the accumulated cost
    # of starting a fresh Qt Quick engine for each panel.
    set(fractional_tests crosspoint_fractional crosspoint_fractional_lighting
        crosspoint_fractional_profiles crosspoint_fractional_devices crosspoint_fractional_actions)
    set_tests_properties(${editor_tests} ${fractional_tests} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;ALSOFT_DRIVERS=null;QTEST_FUNCTION_TIMEOUT=30000"
        FAIL_REGULAR_EXPRESSION "TypeError|ReferenceError|Unable to assign|Binding loop|qrc:/")
    set_tests_properties(${editor_tests} PROPERTIES TIMEOUT 150)
    set_tests_properties(${fractional_tests} PROPERTIES TIMEOUT 120)
    set_property(TEST ${fractional_tests} APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.25")
    add_test(NAME crosspoint_sampler COMMAND test-crosspoint-sampler)
    set_tests_properties(crosspoint_sampler PROPERTIES TIMEOUT 15)
    add_test(NAME crosspoint_screencast COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/screencast.py" "$<TARGET_FILE:test-crosspoint-screencast>")
    set_tests_properties(crosspoint_screencast PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77)
    add_test(NAME crosspoint_monitor COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/monitor.py" "$<TARGET_FILE:test-crosspoint-monitor>")
    set_tests_properties(crosspoint_monitor PROPERTIES TIMEOUT 35 SKIP_RETURN_CODE 77)
    add_test(NAME crosspoint_playback COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/playback.py" "$<TARGET_FILE:test-crosspoint-playback>")
    # Each channel is a single frame in a real-time PipeWire graph. Keep
    # competing test renderers out of the measurement's 256-frame deadlines.
    set_tests_properties(crosspoint_playback PROPERTIES RUN_SERIAL TRUE TIMEOUT 45 SKIP_RETURN_CODE 77)
    add_test(NAME crosspoint_micstream COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/micstream.py" "$<TARGET_FILE:test-crosspoint-micstream>")
    set_tests_properties(crosspoint_micstream PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77)
    add_test(NAME crosspoint_voiceroute COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/voiceroute.py" "$<TARGET_FILE:test-crosspoint-voiceroute>"
        "$<TARGET_FILE:crosspoint_voiceplugin>")
    set_tests_properties(crosspoint_voiceroute PROPERTIES TIMEOUT 55 SKIP_RETURN_CODE 77)
    add_test(NAME crosspoint_voice COMMAND test-crosspoint-voice "$<TARGET_FILE:crosspoint_voiceplugin>")
    set_tests_properties(crosspoint_voice PROPERTIES TIMEOUT 12)
    add_test(NAME crosspoint_session COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/session.py" "$<TARGET_FILE:crosspoint>")
    set_tests_properties(crosspoint_session PROPERTIES TIMEOUT 25)
    find_program(KWIN_WAYLAND kwin_wayland)
    if(KWIN_WAYLAND)
        add_test(NAME crosspoint_focus COMMAND "${PROJECT_SOURCE_DIR}/shared/tests/wayland-session"
            "${DBUS_RUN_SESSION}" "${KWIN_WAYLAND}" "$<TARGET_FILE:test-crosspoint>"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/focus")
        set_tests_properties(crosspoint_focus PROPERTIES TIMEOUT 30)
        add_test(NAME crosspoint_text COMMAND "${PROJECT_SOURCE_DIR}/shared/tests/wayland-session"
            "${DBUS_RUN_SESSION}" "${KWIN_WAYLAND}" "$<TARGET_FILE:test-crosspoint-text>"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/text")
        set_tests_properties(crosspoint_text PROPERTIES TIMEOUT 35)
    endif()
endif()
