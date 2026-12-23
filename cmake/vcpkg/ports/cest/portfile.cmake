# Cest is header-only: one (release) configuration is enough.
set(VCPKG_BUILD_TYPE release)

vcpkg_from_github(
  OUT_SOURCE_PATH SOURCE_PATH
  REPO GuillaumeLaurin/Cest
  REF "v${VERSION}"
  SHA512 9fe651e9b106eae08fc62d4d0ac20d822e1de41fa69be034d78d310f5dd8947d1de490147f6d0368013aa2827e8d1b2fa85bd6eec32873235f8cde0f91c7bcbf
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
