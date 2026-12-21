qt_add_executable(mcp-test main.cpp)
set_source_files_properties(main.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(mcp-test PRIVATE library_core library_mcp_media Qt6::Gui Qt6::Test)
set_target_properties(mcp-test PROPERTIES
    DEBUG_POSTFIX d)
add_dependencies(mcp-test library)
add_test(NAME library_mcp COMMAND mcp-test "$<TARGET_FILE:library-mcp>" "$<TARGET_FILE:library>")
set_tests_properties(library_mcp PROPERTIES TIMEOUT 30)
