# Qt deploys frameworks, plugins and QML imports into the installed copy.
# Keep each bundle and its deployment script in the same install component.
foreach(app IN LISTS apps)
    install(TARGETS ${app} BUNDLE DESTINATION . CONFIGURATIONS Release COMPONENT ${app})
    qt_generate_deploy_qml_app_script(TARGET ${app} OUTPUT_SCRIPT deploy)
    install(CODE "if(CMAKE_INSTALL_CONFIG_NAME STREQUAL \"Release\")
        include(\"${deploy}\")
    endif()" COMPONENT ${app})
endforeach()
