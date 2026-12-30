# Example programs. Each one is a single file that uses only the public API, so it can be
# copied into another project as a starting point.
foreach(example detect_image hsv_from_region camera_loop marker_altitude custom_shape)
  add_executable(example_${example} ${example}.cpp)
  target_link_libraries(example_${example} PRIVATE opencia::opencia)
endforeach()

# These two open windows, so they need OpenCV with highgui.
if(OPENCIA_HAVE_GUI)
  foreach(example pick_hsv tune_detector)
    add_executable(example_${example} ${example}.cpp)
    target_link_libraries(example_${example} PRIVATE opencia::gui)
  endforeach()
endif()
