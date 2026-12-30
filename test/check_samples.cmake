# Runs opencia_cli on the pictures in samples/ and checks that each finds the number of
# objects that samples/README.md promises. Called by CTest (see CMakeLists.txt).
#
#   cmake -DCLI=<opencia_cli> -DSOURCE_DIR=<repository> -P test/check_samples.cmake

function(expect_detections expected)
  execute_process(
    COMMAND ${CLI} detect ${ARGN} --json
    WORKING_DIRECTORY ${SOURCE_DIR}
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
    RESULT_VARIABLE status)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "opencia_cli detect ${ARGN} failed (${status}):\n${errors}")
  endif()
  string(REGEX MATCHALL "\"accepted\":true" accepted "${output}")
  list(LENGTH accepted count)
  if(NOT count EQUAL expected)
    message(FATAL_ERROR "${ARGN}: expected ${expected} detection(s), got ${count}\n${output}")
  endif()
  message(STATUS "ok: ${count} detection(s) for ${ARGN}")
endfunction()

expect_detections(4 samples/red_markers.jpg --config config/red_ellipses.yaml)
expect_detections(2 samples/orange_cone.jpg --config config/orange_cone.yaml --max-results 3)
expect_detections(1 samples/shapes.jpg --shape triangle --color blue --max-results 5)
expect_detections(1 samples/shapes.jpg --shape polygon --vertices 6 --color green --max-results 5)
expect_detections(4 samples/markers_from_above.jpg --shape circle --max-results 4)
