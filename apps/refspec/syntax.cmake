# Prefer the platform framework. A runtime-only KDE install needs the headers
# too. Build against the same Qt kit, only when a Refspec target is requested.
find_package(KF6SyntaxHighlighting 6.20 QUIET CONFIG)
if(TARGET KF6::SyntaxHighlighting)
    return()
endif()

include(ExternalProject)
set(kf_series 6.20)
set(kf_version ${kf_series}.0)
set(frameworks https://download.kde.org/stable/frameworks/${kf_series})
set(sdk "${CMAKE_CURRENT_BINARY_DIR}/syntax-sdk-${kf_version}")
set(archive "${sdk}/lib/libKF6SyntaxHighlighting.a")
set(headers "${sdk}/include/KF6/KSyntaxHighlighting")
file(MAKE_DIRECTORY "${headers}")

# Multi-config Ninja extracts each pinned archive once per configuration.
# Keep the original timestamps so the shared Release library builds once.
# Give each new version a fresh build tree to avoid stale objects.
# Forward the selected SDK even when Ninja runs outside the configure shell.
string(REPLACE ";" "|" syntax_prefix "${CMAKE_PREFIX_PATH}")
set(syntax_toolchain "-DCMAKE_PREFIX_PATH=${syntax_prefix}")
if(APPLE)
    list(APPEND syntax_toolchain "-DCMAKE_OSX_SYSROOT=${CMAKE_OSX_SYSROOT}"
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
ExternalProject_Add(refspec_ecm EXCLUDE_FROM_ALL TRUE
    URL "${frameworks}/extra-cmake-modules-${kf_version}.tar.xz"
    BINARY_DIR "${sdk}/ecm-build" DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    URL_HASH SHA256=3711de8572db5da618efe3f28cc094ca25a1abb0bddffc63dced12c4f8caae5f
    CMAKE_GENERATOR Ninja
    LIST_SEPARATOR "|"
    CMAKE_ARGS ${syntax_toolchain} -DCMAKE_INSTALL_PREFIX=${sdk} -DBUILD_TESTING=OFF -DBUILD_DOC=OFF
    LOG_INSTALL ON)
ExternalProject_Add(refspec_syntax EXCLUDE_FROM_ALL TRUE DEPENDS refspec_ecm
    URL "${frameworks}/syntax-highlighting-${kf_version}.tar.xz"
    BINARY_DIR "${sdk}/syntax-build" DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    URL_HASH SHA256=6e2862a3857c11e9a75accc6e3acfcc16f634ee878586b4d2a97b573f52bfdc0
    CMAKE_GENERATOR Ninja
    LIST_SEPARATOR "|"
    CMAKE_ARGS ${syntax_toolchain} -DCMAKE_INSTALL_PREFIX=${sdk} -DECM_DIR=${sdk}/share/ECM/cmake
        -DQt6_DIR=${Qt6_DIR} -DQt6Core_DIR=${Qt6Core_DIR}
        -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DCMAKE_BUILD_TYPE=Release
        -DKDE_INSTALL_LIBDIR=lib -DBUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF
        -DKF_SKIP_PO_PROCESSING=ON -DCMAKE_DISABLE_FIND_PACKAGE_Qt6Quick=ON
        -DBUILD_codeeditor=OFF -DBUILD_codepdfprinter=OFF
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --parallel 4
    INSTALL_BYPRODUCTS "${archive}"
    LOG_INSTALL ON)

add_library(KF6::SyntaxHighlighting STATIC IMPORTED)
set_target_properties(KF6::SyntaxHighlighting PROPERTIES
    IMPORTED_LOCATION "${archive}"
    INTERFACE_INCLUDE_DIRECTORIES "${headers}"
    INTERFACE_LINK_LIBRARIES "Qt6::Gui;Qt6::Network")
add_dependencies(KF6::SyntaxHighlighting refspec_syntax)
