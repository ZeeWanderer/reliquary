vcpkg_download_distfile(archive
    URLS "https://www.ladspa.org/download/ladspa_sdk_${VERSION}.tgz"
    FILENAME "ladspa_sdk_${VERSION}.tgz"
    SHA512 c096e70d245c50ffad379f2c9aab2735c205dfe7c27b5710cad6e43b39f8accc7b8bd2cd7ebbea2c399ad76018b3d4c701ed271de552d098b12ab218a58f0497
)
vcpkg_extract_source_archive(source ARCHIVE "${archive}")
file(INSTALL "${source}/src/ladspa.h" DESTINATION "${CURRENT_PACKAGES_DIR}/include")
vcpkg_install_copyright(FILE_LIST "${source}/doc/COPYING")
