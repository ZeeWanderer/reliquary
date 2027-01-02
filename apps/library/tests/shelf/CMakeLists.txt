set_source_files_properties(main.cpp chooser.cpp concurrent.cpp engine.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
qt_add_executable(shelf-test main.cpp)
target_link_libraries(shelf-test PRIVATE reliquary_desktop library_shelf library_reader library_core Qt6::Test Qt6::GuiPrivate)
set(shelf_command ${library_desktop} $<TARGET_FILE:shelf-test> "${library_source}/src/Main.qml")
add_test(NAME shelf COMMAND ${shelf_command})
add_test(NAME reflow_reader COMMAND ${shelf_command} reader)
add_test(NAME fixed_reader COMMAND ${shelf_command} fixedReader)
# Allow for the complete set of catalog writes, reader checks and Wayland
# captures on slower storage. QtTest still times each interaction separately.
set_tests_properties(shelf reflow_reader fixed_reader PROPERTIES TIMEOUT 90 ENVIRONMENT "QT_QPA_PLATFORM=wayland" LABELS "integration;graphics")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    qt_add_executable(chooser-test chooser.cpp)
    target_link_libraries(chooser-test PRIVATE library_shelf library_core Qt6::Test)
    add_test(NAME chooser COMMAND "${DBUS_RUN_SESSION}" -- $<TARGET_FILE:chooser-test>)

    qt_add_executable(concurrent-test concurrent.cpp)
    target_link_libraries(concurrent-test PRIVATE library_shelf library_reader library_core Qt6::Test Qt6::Concurrent)
    add_dependencies(concurrent-test library)
    qt_add_executable(engine-test engine.cpp)
    target_link_libraries(engine-test PRIVATE library_reader library_core Qt6::Quick Qt6::Test)
    add_test(NAME reader_engine COMMAND engine-test)
    set_tests_properties(reader_engine PROPERTIES TIMEOUT 30)

    # Test the same sibling-worker discovery used by the launcher and install.
    set_target_properties(shelf-test concurrent-test engine-test PROPERTIES
        DEBUG_POSTFIX d)
    add_test(NAME concurrent COMMAND ${library_desktop} $<TARGET_FILE:concurrent-test>
        "$<TARGET_FILE:library-mcp>" "$<TARGET_FILE:library>" "${library_source}/src/Main.qml")
    # Private buses must not start the user's portal services, which can
    # outlive the test while holding its output pipe open.
    set_tests_properties(concurrent PROPERTIES TIMEOUT 45 LABELS "integration;graphics"
        ENVIRONMENT "QT_QPA_PLATFORM=wayland;QT_NO_XDG_DESKTOP_PORTAL=1")
    if(NOT KWIN_WAYLAND)
        set_tests_properties(shelf reflow_reader fixed_reader concurrent PROPERTIES RESOURCE_LOCK library_display)
    endif()
endif()
