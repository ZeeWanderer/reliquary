# Qt deploys frameworks, plugins and QML imports into the installed copy.
# Keep each bundle and its deployment script in the same install component.
foreach(app IN LISTS apps)
    install(TARGETS ${app} BUNDLE DESTINATION . CONFIGURATIONS Release COMPONENT ${app})
    # Homebrew Qt's compiled-in share/qt paths don't match the bundle layout.
    # Replace the build-tree qt.conf before macdeployqt seals Resources.
    install(FILES "${CMAKE_CURRENT_LIST_DIR}/qt.conf"
        DESTINATION "${bundle_${app}}.app/Contents/Resources" CONFIGURATIONS Release COMPONENT ${app})
    qt_generate_deploy_qml_app_script(TARGET ${app} OUTPUT_SCRIPT deploy)
    install(CODE "if(CMAKE_INSTALL_CONFIG_NAME STREQUAL \"Release\")
        include(\"${deploy}\")
    endif()" COMPONENT ${app})
endforeach()
