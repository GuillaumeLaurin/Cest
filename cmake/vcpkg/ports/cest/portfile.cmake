# Cest is header-only: one (release) configuration is enough.
set(VCPKG_BUILD_TYPE release)

vcpkg_from_github(
  OUT_SOURCE_PATH SOURCE_PATH
  REPO GuillaumeLaurin/Cest
  REF "v${VERSION}"
  SHA512 e1bfffde34e708a7ac1a05cada5b494138bac7aa20ef15dd210adff9563872e54071f1ee9590bb95062ffcb82a63485fea60df904ce3187f8df4c3cedd6a3ecb
  HEAD_REF main
)

vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS
  FEATURES
    table CEST_WITH_TABULATE
)

vcpkg_cmake_configure(
  SOURCE_PATH "${SOURCE_PATH}"
  OPTIONS
    -DBUILD_TESTS:BOOL=OFF
    -DCEST_EXAMPLE:BOOL=OFF
    -DCEST_VCPKG:BOOL=ON
    -DCEST_PORT:STRING=${PORT}
    -DCMAKE_CXX_SCAN_FOR_MODULES:BOOL=OFF
    -DCMAKE_EXPORT_PACKAGE_REGISTRY:BOOL=OFF
    ${FEATURE_OPTIONS}
)

vcpkg_cmake_install()
vcpkg_cmake_config_fixup()

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE.md")
