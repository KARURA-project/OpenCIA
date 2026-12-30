# Runs every non-interactive opencia_cli command and checks the exit code and the output.
# Called by CTest (see CMakeLists.txt).
#
#   cmake -DCLI=<opencia_cli> -DSOURCE_DIR=<repository> -DWORK_DIR=<scratch> -P <this file>

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/photos/not_an_image.jpg" "${WORK_DIR}/empty")
set(markers "${SOURCE_DIR}/samples/red_markers.jpg")
set(shapes "${SOURCE_DIR}/samples/shapes.jpg")

# expect(<exit code> <regex for stdout + stderr> <arguments>...)
function(expect code pattern)
  execute_process(COMMAND "${CLI}" ${ARGN} WORKING_DIRECTORY "${WORK_DIR}" TIMEOUT 60
                  RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT status STREQUAL "${code}" OR NOT "${out}${err}" MATCHES "${pattern}")
    message(FATAL_ERROR "opencia_cli ${ARGN}\nexpected ${code} and '${pattern}', "
                        "got ${status}:\n${out}${err}")
  endif()
endfunction()

function(expect_file path)
  if(NOT EXISTS "${WORK_DIR}/${path}")
    message(FATAL_ERROR "${path} was not written")
  endif()
endfunction()

# Help, version and unknown commands.
expect(2 "Usage: opencia_cli")
foreach(option IN ITEMS help -h --help)
  expect(0 "Usage: opencia_cli" ${option})
endforeach()
expect(0 "Usage: opencia_cli" detect --help)
expect(0 "openCIA [0-9.]+, OpenCV [0-9.]+.*GUI tools:" version)
expect(2 "unknown command 'fly'" fly)

# detect: inputs. The folder holds one image, one other file and one earlier result.
configure_file("${markers}" "${WORK_DIR}/photos/b.JPG" COPYONLY)
configure_file("${markers}" "${WORK_DIR}/photos/b_opencia.jpg" COPYONLY)
file(WRITE "${WORK_DIR}/photos/notes.txt" "text")
expect(0 "^[^\n]*b.JPG: [0-9]+x[0-9]+ 1 detection[^\n]*\n  #1 ellipse [^\n]*\n$" detect photos)
expect(2 "at least one image" detect)
expect(2 "at least one image" detect empty)
expect(1 "missing.jpg: file_not_found" detect missing.jpg)
string(ASCII 1 control)
expect(1 "\"source\":\"a[\\]\"[\\][\\][\\]u0001b\",\"status\":\"file_not_found\"" detect "a\"\\${control}b" --json)

# detect: output.
expect(0 "saved photos.b_opencia.jpg" detect photos/b.JPG --save)
expect(0 "saved out.deep.b_opencia.jpg" detect photos/b.JPG --save-dir out/deep)
expect_file(out/deep/b_opencia.jpg)
expect(1 "cannot write" detect photos/b.JPG --save-dir photos/notes.txt)
expect(0 "\\[aspect_ratio\\]" detect "${shapes}" --shape circle --color green --rejected)
expect(0 "\"rejected\":\\[{.*\"accepted\":false.*},{" detect "${shapes}" --shape circle
       --color 0,179,60,255,50,255 --rejected --json)

# Detector options reach the parameters.
expect(0 "wrote all.yaml" config all.yaml --shape polygon --vertices 5 --color red --color blue
       --scale 0.5 --min-score 0.7 --min-area 60 --large-area 9000 --max-results 3 --open 3
       --close 5 --log-level info --debug-dir dbg)
file(READ "${WORK_DIR}/all.yaml" yaml)
foreach(line IN ITEMS "type: polygon" "polygon_vertices: 5" "processing_scale: (0.5|5.0*e-01)"
        "min_area_px: 60" "large_area_px: 9000" "max_results: 3" "open_kernel_px: 3"
        "close_kernel_px: 5" "log_level: info" "output_dir: \"?dbg" "h_min: *160.*h_min: *95")
  if(NOT yaml MATCHES "${line}")
    message(FATAL_ERROR "'${line}' is missing in:\n${yaml}")
  endif()
endforeach()
expect(0 "wrote copy.json" config copy.json --config all.yaml)
expect(1 "cannot write" config no/such/dir.yaml)
expect(2 "config needs one output file" config)

# Rejected option values.
expect(2 "cannot open" detect "${markers}" --config missing.yaml)
expect(2 "unknown shape 'blob'" detect "${markers}" --shape blob)
foreach(color IN ITEMS pink 1,2,3 1,2,3,4,5,x 1,2,9,4,5,6 1,2,3,4,5,6,)
  expect(2 "bad --color" detect "${markers}" --color ${color})
endforeach()
expect(2 "bad number for --scale" detect "${markers}" --scale 0.5x)
expect(2 "bad integer for --open" detect "${markers}" --open many)
expect(2 "unknown log level 'loud'" detect "${markers}" --log-level loud)
expect(2 "processing_scale must be" detect "${markers}" --scale 2)
expect(2 "unsupported option for hu: --shape" hu "${markers}" --shape circle)
expect(2 "unsupported option for version" version --json)
expect(2 "missing value for --scale" detect "${markers}" --scale)

# hu: the printed moments work as a template for the same picture.
execute_process(COMMAND "${CLI}" hu "${shapes}" --color blue RESULT_VARIABLE status
                OUTPUT_VARIABLE hu)
if(NOT status STREQUAL "0" OR NOT hu MATCHES "template_hu_moments: \\[[^\n]*\\]")
  message(FATAL_ERROR "hu failed: ${hu}")
endif()
file(WRITE "${WORK_DIR}/template.yaml"
     "color:\n  ranges:\n    - { preset: blue }\nshape:\n  type: template\n  ${CMAKE_MATCH_0}\n")
expect(0 " 1 detection.*#1 template 100.0%" detect "${shapes}" --config template.yaml)
expect(1 "no blob of the selected color" hu "${markers}" --color 60,61,254,255,254,255)
expect(1 "cannot open" hu missing.jpg)
expect(2 "hu needs one image" hu)
expect(2 "bad --color" hu "${markers}" --color pink)

# brightness, bench and capture.
expect(0 "^[0-9]+\\.[0-9][0-9]\n$" brightness "${markers}" --reduction 8)
expect(1 "file_not_found" brightness missing.jpg)
expect(1 "invalid_params" brightness "${markers}" --reduction 3)
expect(2 "brightness needs one image" brightness)
expect(0 "2 runs, scale 1.000.*median ms: decode.*min total" bench "${markers}" --runs 2)
expect(1 "cannot open" bench missing.jpg)
expect(2 "bench needs one image" bench)
expect(2 "unknown shape" bench "${markers}" --shape blob)
expect(2 "--backend must be" capture x.jpg --backend webcam)
expect(2 "capture needs one output path" capture)
expect(2 "error:" capture x.jpg --width wide)
