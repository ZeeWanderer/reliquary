# All runtime products and artwork stay in the checkout. Escape literal
# percent signs in Exec (the reader's %f is supplied by the template).
set(entries ${apps})
if("library" IN_LIST apps)
    list(APPEND entries library-reader)
endif()
foreach(name IN LISTS entries)
    set(desktop_exec "${PROJECT_SOURCE_DIR}/bin/${name}")
    string(REPLACE "%" "%%" desktop_exec "${desktop_exec}")
    set(entry "${CMAKE_CURRENT_BINARY_DIR}/${name}.desktop")
    configure_file("${CMAKE_CURRENT_LIST_DIR}/${name}.desktop.in" "${entry}" @ONLY)
    install(FILES "${entry}" DESTINATION share/applications CONFIGURATIONS Release)
endforeach()
