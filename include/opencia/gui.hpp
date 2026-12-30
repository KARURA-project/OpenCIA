// Interactive tuning tools based on OpenCV HighGUI (library target opencia::gui).
//
// These functions open windows, so they need a desktop session. Flight code links only
// the core target opencia::opencia, which has no HighGUI dependency.
#pragma once

#include <opencv2/core.hpp>
#include <string>

#include "opencia/color.hpp"
#include "opencia/detector.hpp"

namespace opencia {

/// @brief Click on the target to collect HSV samples and get a suggested HsvRange.
///
/// Left click adds the pixel under the cursor to the samples and prints its HSV value and
/// the updated suggestion; right click prints the value without adding it. A second window
/// shows the mask of the current suggestion. Keys: r = reset samples, Esc/q/Enter = finish.
/// @param image BGR image.
/// @param max_display_size Longest window side in pixels; larger images are shown scaled.
/// @return The suggested range (the full range when no sample was taken).
HsvRange run_hsv_picker(const cv::Mat& image, int max_display_size = 1280);

/// @brief Interactive detector tuner with trackbars for the first HSV range, the minimum
/// score and the minimum area.
///
/// The annotated result is redrawn on every change. Click on a blob to print its scores,
/// Hu moments and reject reason. Keys: m = toggle mask view, d = toggle rejected
/// candidates, s = save the annotated image next to @p save_stem, Esc/q/Enter = finish.
/// @param image BGR image.
/// @param params Starting parameters.
/// @param save_stem Path prefix for the 's' key (e.g. "out/frame"); empty disables saving.
/// @param max_display_size Longest window side in pixels.
/// @return The tuned parameters.
DetectorParams run_detection_tuner(const cv::Mat& image, const DetectorParams& params,
                                   const std::string& save_stem = std::string(),
                                   int max_display_size = 1280);

/// @brief Show an annotated result in a window (YOLO `show=True`).
/// @param image Input image to annotate.
/// @param result Detections to display.
/// @param window_name HighGUI window title.
/// @param max_display_size Maximum length of the displayed image in pixels.
/// @param wait_ms Passed to cv::waitKey; 0 waits for a key press.
/// @return The key code from cv::waitKey.
int show_detections(const cv::Mat& image, const DetectionResult& result,
                    const std::string& window_name = "openCIA", int wait_ms = 0,
                    int max_display_size = 1280);

}  // namespace opencia
