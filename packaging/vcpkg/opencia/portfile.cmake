# Local overlay. The source tree is supplied by the checkout, not a remote tag.
get_filename_component(SOURCE_PATH "${CURRENT_PORT_DIR}/../../.." ABSOLUTE)
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DOPENCIA_BUILD_TOOLS=OFF
        -DOPENCIA_BUILD_TESTS=OFF
        -DOPENCIA_BUILD_EXAMPLES=OFF
        -DOPENCIA_BUILD_GUI=OFF
        -DOPENCIA_WITH_VIDEOIO=OFF
        -DOPENCIA_INSTALL=ON
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/opencia)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include"
                    "${CURRENT_PACKAGES_DIR}/debug/share"
                    "${CURRENT_PACKAGES_DIR}/share/licenses")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
