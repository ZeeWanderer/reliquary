add_library(tracker_core STATIC src/domain.cpp src/releases.cpp src/folders.cpp src/store.cpp src/comparison.cpp src/providers.cpp)
target_sources(tracker_core PUBLIC FILE_SET CXX_MODULES FILES
    src/domain.cppm src/store.cppm src/providers.cppm src/comparison.cppm)
target_link_libraries(tracker_core PUBLIC Qt6::Core)
set_source_files_properties(src/folders.cpp src/domain.cpp src/releases.cpp src/store.cpp src/comparison.cpp src/providers.cpp
    tests/core.cpp tests/drawer.cpp tests/window.cpp tests/responsiveness.cpp tests/git.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)

add_subdirectory(src)
if(BUILD_TESTING)
    add_executable(test-core tests/core.cpp)
    target_link_libraries(test-core PRIVATE tracker_core)
    add_test(NAME core COMMAND test-core)
    add_test(NAME tracker_instance COMMAND "${DBUS_RUN_SESSION}" -- "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/instance.py" $<TARGET_FILE:tracker>)
    set_tests_properties(tracker_instance PROPERTIES TIMEOUT 40)
    add_test(NAME desktop COMMAND tracker --demo --capture "${CMAKE_CURRENT_BINARY_DIR}/demo.png")
    set_tests_properties(desktop PROPERTIES TIMEOUT 15
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
        FAIL_REGULAR_EXPRESSION "ReferenceError|TypeError|is not a type|Unable to assign|Binding loop|qrc:/")

    add_executable(test-drawer tests/drawer.cpp)
    target_link_libraries(test-drawer PRIVATE tracker_desktop Qt6::Test)
    add_test(NAME drawer COMMAND test-drawer)
    add_executable(test-window tests/window.cpp tests/responsiveness.cpp tests/folders.cpp tests/scroll.cpp tests/tabs.cpp tests/refresh.cpp tests/clipboard.cpp tests/git.cpp)
    target_link_libraries(test-window PRIVATE tracker_desktop tracker_mcp Qt6::Test)
    # Provider fixtures exercise the same sibling module lookup as Tracker.
    set_target_properties(test-window PROPERTIES DEBUG_POSTFIX d)
    add_test(NAME tracker_mcp COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp.py"
        $<TARGET_FILE:tracker-mcp> $<TARGET_FILE:test-window> $<TARGET_FILE:tracker> $<TARGET_FILE:tracker_http>)
    set_tests_properties(tracker_mcp PROPERTIES TIMEOUT 45)
    add_test(NAME mcp-sync COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --mcp-sync $<TARGET_FILE:tracker-mcp>)
    add_test(NAME tracker_responsiveness COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --responsiveness)
    add_test(NAME window COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml")
    add_test(NAME scroll COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --scroll)
    add_test(NAME folders COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --folders)
    add_test(NAME tabs COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --tabs)
    add_test(NAME refresh COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --refresh)
    add_test(NAME clipboard COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --clipboard)
    add_test(NAME draft-recovery COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --draft-recovery)
    add_test(NAME comparison COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --comparison)
    add_test(NAME catalogue-git COMMAND test-window "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.qml" --git)
    set_tests_properties(tracker_responsiveness window scroll folders tabs refresh clipboard draft-recovery comparison mcp-sync catalogue-git PROPERTIES TIMEOUT 30
        FAIL_REGULAR_EXPRESSION "ReferenceError|TypeError|Unable to assign|Binding loop|Model size of -|DelegateModel::cancel"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_SOURCE_DIR}/tests/display.json;QT_QUICK_BACKEND=software")
    set_property(TEST scroll APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.5")
endif()
