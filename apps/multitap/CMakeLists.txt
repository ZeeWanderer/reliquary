add_subdirectory(src)

if(BUILD_TESTING)
    add_subdirectory(lab)
    add_test(NAME multitap_setup COMMAND test-multitap-setup)
    add_test(NAME multitap_pads COMMAND test-multitap-pads)
    add_test(NAME multitap_live COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/live.py" "$<TARGET_FILE:test-multitap-host>")
    set_tests_properties(multitap_live PROPERTIES TIMEOUT 40)
    add_test(NAME multitap_startup COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/startup.py" "$<TARGET_FILE:test-multitap-host>")
    set_tests_properties(multitap_startup PROPERTIES TIMEOUT 30)
    add_test(NAME multitap_pad_launch COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/pad_launch.py")
    add_test(NAME multitap_compatibility COMMAND test-multitap-compatibility)
    add_test(NAME multitap_anchors COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/anchors.py")
    add_test(NAME multitap_guest_mouse COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/guest_mouse.py" "$<TARGET_FILE:test-multitap>" "$<TARGET_FILE:multitap-steam>")
    add_test(NAME multitap_control COMMAND "${DBUS_RUN_SESSION}" -- "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/control.py" "$<TARGET_FILE:multitap>" "$<TARGET_FILE:test-multitap-host>")
    set_tests_properties(multitap_control PROPERTIES TIMEOUT 45)
    add_test(NAME multitap_session COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/session.py" "$<TARGET_FILE:multitap-steam>")
    add_test(NAME multitap_host COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/host.py" "$<TARGET_FILE:test-multitap-host>")
    add_test(NAME multitap_overlay COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/overlay.py" "$<TARGET_FILE:test-multitap-host>")
    add_test(NAME multitap_window COMMAND test-multitap)
    add_test(NAME multitap_fractional COMMAND test-multitap display multilingualNames compatibility keyTravel controllerOrder steamOrder scopeBuddy liveControls)
    add_test(NAME multitap_hidpi COMMAND test-multitap display multilingualNames compatibility keyTravel controllerOrder steamOrder scopeBuddy liveControls)
    set_tests_properties(multitap_window multitap_fractional multitap_hidpi PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_SOURCE_DIR}/tests/display.json;QT_QUICK_BACKEND=software")
    set_tests_properties(multitap_window multitap_fractional multitap_hidpi multitap_guest_mouse PROPERTIES
        TIMEOUT 30
        FAIL_REGULAR_EXPRESSION "ReferenceError|TypeError|Unable to assign|Binding loop|qrc:/")
    set_property(TEST multitap_fractional APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.5")
    set_property(TEST multitap_hidpi APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=2")
    set_tests_properties(multitap_session PROPERTIES TIMEOUT 20 ENVIRONMENT "MULTITAP_DIAGNOSTICS=0")
    set_tests_properties(multitap_host multitap_overlay PROPERTIES TIMEOUT 30)
endif()
