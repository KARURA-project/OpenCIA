cmake_minimum_required(VERSION 3.16)

# The version lives in one place: kVersionString in include/opencia/common.hpp.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/opencia/common.hpp" _opencia_version_line
     REGEX "kVersionString = \"[0-9]+\\.[0-9]+\\.[0-9]+\"")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" OPENCIA_VERSION "${_opencia_version_line}")

project(opencia VERSION ${OPENCIA_VERSION} LANGUAGES CXX)

# When openCIA is pulled in with add_subdirectory() (for example as a git submodule), only
# the libraries are built: no tools, tests, examples or install rules, and no changes to
# the parent project's settings. PROJECT_IS_TOP_LEVEL needs CMake 3.21, so compare paths.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  set(OPENCIA_TOP_LEVEL ON)
else()
  set(OPENCIA_TOP_LEVEL OFF)
endif()

option(OPENCIA_BUILD_TOOLS "Build the opencia_cli command-line tool" ${OPENCIA_TOP_LEVEL})
option(OPENCIA_BUILD_EXAMPLES "Build the example programs in examples/" ${OPENCIA_TOP_LEVEL})
option(OPENCIA_BUILD_TESTS "Build the unit tests" ${OPENCIA_TOP_LEVEL})
option(OPENCIA_INSTALL "Generate install rules and the CMake package" ${OPENCIA_TOP_LEVEL})
option(OPENCIA_BUILD_GUI "Build opencia::gui when OpenCV has highgui" ON)
option(OPENCIA_WITH_VIDEOIO "Use OpenCV videoio as the capture_still() fallback" ON)

if(OPENCIA_TOP_LEVEL AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# OpenCV's version file only accepts its own major version, so find_package(OpenCV 4.6)
# would refuse OpenCV 5. Find any version and check the minimum here instead.
if(NOT OpenCV_FOUND)
  find_package(OpenCV REQUIRED)
endif()
if(OpenCV_VERSION VERSION_LESS 4.6.0)
  message(FATAL_ERROR "openCIA needs OpenCV 4.6.0 or newer, found ${OpenCV_VERSION}")
endif()

# OpenCV 5 moved the 2D shape functions (fitEllipse, minEnclosingTriangle, moments, ...)
# into the new "geometry" module.
set(OPENCIA_OPENCV_CORE_LIBS opencv_core opencv_imgproc opencv_imgcodecs)
if(OpenCV_VERSION VERSION_GREATER_EQUAL 5.0.0)
  list(APPEND OPENCIA_OPENCV_CORE_LIBS opencv_geometry)
endif()
# The official Windows distribution bundles the modules in opencv_world.
if(TARGET opencv_world)
  set(OPENCIA_OPENCV_CORE_LIBS opencv_world)
endif()
foreach(_module IN LISTS OPENCIA_OPENCV_CORE_LIBS)
  if(NOT TARGET ${_module})
    message(FATAL_ERROR "openCIA needs the OpenCV module ${_module}")
  endif()
endforeach()

set(_opencia_warnings
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>)

# ---------------------------------------------------------------------------
# opencia::opencia - the core library. No GUI, no ROS; this is what robots link.
# ---------------------------------------------------------------------------
add_library(opencia
  src/color.cpp
  src/common.cpp
  src/detector.cpp
  src/draw.cpp
  src/geometry.cpp
  src/io.cpp
  src/params_io.cpp
  src/shape.cpp
)
add_library(opencia::opencia ALIAS opencia)
target_compile_features(opencia PUBLIC cxx_std_17)
target_compile_options(opencia PRIVATE ${_opencia_warnings})
target_include_directories(opencia
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(opencia PUBLIC ${OPENCIA_OPENCV_CORE_LIBS})
set_target_properties(opencia PROPERTIES POSITION_INDEPENDENT_CODE ON)
set(_opencia_videoio OFF)
if(OPENCIA_WITH_VIDEOIO AND TARGET opencv_videoio)
  target_compile_definitions(opencia PRIVATE OPENCIA_HAVE_VIDEOIO)
  target_link_libraries(opencia PRIVATE opencv_videoio)
  set(_opencia_videoio ON)
endif()
set(_opencia_exports opencia)

# ---------------------------------------------------------------------------
# opencia::gui - interactive tuning tools (HSV picker, tuner, viewer).
# ---------------------------------------------------------------------------
set(OPENCIA_HAVE_GUI OFF)
if(OPENCIA_BUILD_GUI AND TARGET opencv_highgui)
  add_library(opencia_gui src/gui.cpp)
  add_library(opencia::gui ALIAS opencia_gui)
  set_target_properties(opencia_gui PROPERTIES EXPORT_NAME gui POSITION_INDEPENDENT_CODE ON)
  target_compile_options(opencia_gui PRIVATE ${_opencia_warnings})
  target_include_directories(opencia_gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(opencia_gui PUBLIC opencia opencv_highgui)
  list(APPEND _opencia_exports opencia_gui)
  set(OPENCIA_HAVE_GUI ON)
  # Inside another project, build the GUI library only if something links it.
  if(NOT OPENCIA_TOP_LEVEL)
    set_target_properties(opencia_gui PROPERTIES EXCLUDE_FROM_ALL ON)
  endif()
endif()
# Visible to a parent project, which can check it before linking opencia::gui.
if(NOT OPENCIA_TOP_LEVEL)
  set(OPENCIA_HAVE_GUI ${OPENCIA_HAVE_GUI} PARENT_SCOPE)
endif()
message(STATUS "openCIA ${PROJECT_VERSION}: OpenCV ${OpenCV_VERSION}, "
               "GUI ${OPENCIA_HAVE_GUI}, videoio ${_opencia_videoio}")

if(OPENCIA_BUILD_TOOLS)
  add_executable(opencia_cli tools/opencia_cli.cpp)
  set_property(TARGET opencia_cli PROPERTY INSTALL_RPATH_USE_LINK_PATH TRUE)
  target_compile_options(opencia_cli PRIVATE ${_opencia_warnings})
  target_link_libraries(opencia_cli PRIVATE opencia)
  if(OPENCIA_HAVE_GUI)
    target_compile_definitions(opencia_cli PRIVATE OPENCIA_HAVE_GUI)
    target_link_libraries(opencia_cli PRIVATE opencia_gui)
  endif()
  if(SKBUILD)
    install(TARGETS opencia_cli RUNTIME DESTINATION "${SKBUILD_SCRIPTS_DIR}")
  endif()
  add_executable(opencia_make_samples tools/make_samples.cpp)
  target_compile_options(opencia_make_samples PRIVATE ${_opencia_warnings})
  target_link_libraries(opencia_make_samples PRIVATE opencia)
endif()

if(OPENCIA_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(OPENCIA_BUILD_TESTS)
  enable_testing()
  add_executable(opencia_test test/test_opencia.cpp)
  target_compile_options(opencia_test PRIVATE ${_opencia_warnings})
  target_include_directories(opencia_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(opencia_test PRIVATE opencia)
  add_test(NAME opencia_test COMMAND opencia_test)
  add_executable(opencia_sink_test test/test_log_sink.cpp)
  target_link_libraries(opencia_sink_test PRIVATE opencia)
  add_test(NAME opencia_sink_nested COMMAND opencia_sink_test nested)
  add_test(NAME opencia_sink_replace COMMAND opencia_sink_test replace)
  set_tests_properties(opencia_sink_nested opencia_sink_replace PROPERTIES TIMEOUT 5)
  add_executable(opencia_edge_test test/test_edge_cases.cpp)
  target_compile_options(opencia_edge_test PRIVATE ${_opencia_warnings})
  target_include_directories(opencia_edge_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(opencia_edge_test PRIVATE opencia)
  add_test(NAME opencia_edge_test COMMAND opencia_edge_test)
  # The real GUI, camera and CLI sources, compiled against the scripted highgui and videoio
  # headers in test/fakes. Needs neither a display nor a camera, nor those OpenCV modules.
  add_executable(opencia_tools_test
    test/test_tools.cpp tools/opencia_cli.cpp src/gui.cpp src/io.cpp)
  target_compile_definitions(opencia_tools_test PRIVATE
    OPENCIA_CARGO OPENCIA_HAVE_GUI OPENCIA_HAVE_VIDEOIO)
  target_compile_options(opencia_tools_test PRIVATE ${_opencia_warnings})
  target_include_directories(opencia_tools_test BEFORE PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/test/fakes ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(opencia_tools_test PRIVATE opencia)
  add_test(NAME opencia_tools_test COMMAND opencia_tools_test)
  # The sample pictures must keep giving the results that samples/README.md shows.
  if(OPENCIA_BUILD_TOOLS)
    add_test(NAME opencia_cli_validation
      COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:opencia_cli>
        -DIMAGE=${CMAKE_CURRENT_SOURCE_DIR}/samples/red_markers.jpg
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/check_cli.cmake)
    add_test(NAME opencia_cli_commands
      COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:opencia_cli>
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cli-commands
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/check_cli_commands.cmake)
    add_test(NAME opencia_samples
      COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:opencia_cli>
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/check_samples.cmake)
  endif()
endif()

# ---------------------------------------------------------------------------
# Install rules and the CMake package for find_package(opencia).
# ---------------------------------------------------------------------------
if(OPENCIA_INSTALL)
  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)
  install(TARGETS ${_opencia_exports}
    EXPORT openciaTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  )
  if(OPENCIA_BUILD_TOOLS)
    install(TARGETS opencia_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  endif()
  install(DIRECTORY include/opencia DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/opencia)
  install(DIRECTORY config/ DESTINATION ${CMAKE_INSTALL_DATADIR}/opencia/config)
  install(EXPORT openciaTargets
    NAMESPACE opencia::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/opencia
  )
  configure_package_config_file(cmake/openciaConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/openciaConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/opencia
  )
  write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/openciaConfigVersion.cmake
    COMPATIBILITY SameMajorVersion
  )
  install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/openciaConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/openciaConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/opencia
  )
endif()

option(OPENCIA_DEB "Package the CLI and static C++ development files for Debian" OFF)
if(OPENCIA_DEB AND OPENCIA_TOP_LEVEL)
  if(NOT OPENCIA_INSTALL OR NOT OPENCIA_BUILD_TOOLS OR BUILD_SHARED_LIBS)
    message(FATAL_ERROR "DEB requires install rules, tools and static openCIA libraries")
  endif()
  set(CPACK_GENERATOR DEB)
  set(CPACK_PACKAGE_CONTACT "hap231 <karura.urc@gmail.com>")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Color and shape detection with OpenCV")
  set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_SECTION graphics)
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "libopencv-dev (>= 4.6.0)")
  install(FILES LICENSE DESTINATION share/doc/opencia RENAME copyright)
  include(CPack)
endif()
