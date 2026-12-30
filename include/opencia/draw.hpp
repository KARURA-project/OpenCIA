// YOLO-style annotation of detection results.
#pragma once

#include <opencv2/core.hpp>
#include <string>

#include "opencia/detector.hpp"

namespace opencia {

/// @brief What draw_detections() puts on the image.
struct DrawOptions {
    bool draw_box = true;        ///< Axis-aligned bounding box.
    bool draw_label = true;      ///< Text "#rank shape score% (x, y)" above the box.
    bool draw_centroid = true;   ///< Dot at the centroid.
    bool draw_model = true;      ///< Outline of the fitted model.
    bool draw_contour = false;   ///< Blob contour.
    bool draw_rejected = false;  ///< Rejected candidates in gray, labeled with the reason.
    /// Text size; 0 picks one from the image size.
    double font_scale = 0.0;
    /// Line width in pixels; 0 picks one from the image size.
    int thickness = 0;
};

/// @brief Text used for a detection label, e.g. "#1 ellipse 93.2% (812, 455)".
/// Large blobs read "#1 large blob (812, 455)"; rejected candidates end with the reason.
/// @param detection Detection to label.
/// @param rank 1-based position in DetectionResult::detections; 0 omits the "#n" prefix.
std::string format_label(const Detection& detection, int rank);

/// @brief Draw boxes, labels, centroids and models onto @p image in place.
///
/// @p image may be the original picture or any resized copy of it (for example the
/// half-size picture used for processing, or a window-sized preview): coordinates are
/// scaled by image.size() / result.image_size.
/// @param result Detections in the original image coordinates.
/// @param options Controls the annotations and labels.
/// @param image CV_8UC3 image; grayscale images are converted to BGR first.
void draw_detections(cv::Mat& image, const DetectionResult& result,
                     const DrawOptions& options = DrawOptions());

/// @brief Return an annotated copy of @p image (see draw_detections()).
cv::Mat annotate(const cv::Mat& image, const DetectionResult& result,
                 const DrawOptions& options = DrawOptions());

}  // namespace opencia
