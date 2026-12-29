add_executable(test-multitap-direct main.cpp steam.cpp tests.cpp)
target_sources(test-multitap-direct PRIVATE FILE_SET CXX_MODULES FILES direct.cppm)
target_link_libraries(test-multitap-direct PRIVATE Qt6::Quick)
set_target_properties(test-multitap-direct PROPERTIES AUTOMOC OFF AUTOUIC OFF CXX_SCAN_FOR_MODULES ON)

add_test(NAME multitap_direct COMMAND test-multitap-direct --self-test)
set_tests_properties(multitap_direct PROPERTIES TIMEOUT 12
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
