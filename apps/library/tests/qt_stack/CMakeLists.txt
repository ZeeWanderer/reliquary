qt_add_executable(shelf-probe main.cpp)
qt_add_qml_module(shelf-probe URI Library.Probe VERSION 1.0 QML_FILES Probe.qml)
target_link_libraries(shelf-probe PRIVATE reliquary_desktop Qt6::QuickControls2 Qt6::Sql libzip::zip)
set_source_files_properties(main.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)

# Exercise ZIP deflation with a synthetic, empty Calibre annotation list.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/META-INF")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/META-INF/calibre_bookmarks.txt" "encoding=json+base64:W10=")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar cf sample.zip --format=zip META-INF/calibre_bookmarks.txt
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY
)
add_test(NAME qt_stack COMMAND ${library_desktop} $<TARGET_FILE:shelf-probe> "${CMAKE_CURRENT_BINARY_DIR}/sample.zip")
set_tests_properties(qt_stack PROPERTIES TIMEOUT 15 ENVIRONMENT "QT_QPA_PLATFORM=wayland" LABELS "integration;graphics")
