// Internal helpers shared between translation units. Not installed, not public API.
#pragma once

#include <cstdint>
#include <opencv2/core.hpp>
#include <string>
#include <vector>

#include "opencia/color.hpp"
#include "opencia/detector.hpp"
#include "opencia/shape.hpp"

namespace opencia::internal {

/// make_color_mask() with a caller-owned scratch buffer, so that a Detector does not
/// allocate a new temporary image for every frame.
void make_color_mask(const cv::Mat& hsv, const std::vector<HsvRange>& ranges, cv::Mat& mask,
                     cv::Mat& scratch);

/// One blob as seen by the shape test, in processing-resolution pixels.
struct BlobView {
    const std::vector<cv::Point>* contour = nullptr;  // Outer contour.
    const std::vector<cv::Point>* hull = nullptr;     // Convex hull of the contour.
    const cv::Mat* region = nullptr;  // CV_8UC1 silhouette (255, holes filled), 1-px border.
    cv::Point region_origin;          // Image position of region(0, 0).
    int area = 0;                     // Number of silhouette pixels.
    cv::Size image_size;              // Size of the processed image.
    HuMoments hu{};                   // Hu moments of the blob pixels (holes kept).
};

/// Outcome of the shape test of one blob.
struct ShapeFit {
    double score = 0.0;
    double aspect_ratio = 1.0;
    RejectReason reason = RejectReason::kNone;
    ShapeModel model;  // In processing-resolution pixels.
};

/// Fit the model of params.type to the blob and apply every acceptance rule.
/// @param canvas Scratch image for rasterizing the model.
ShapeFit fit_shape(const BlobView& blob, const ShapeParams& params, cv::Mat& canvas);

/// Long side / short side of the minimum-area rectangle around the contour pixels.
double aspect_ratio_of(const std::vector<cv::Point>& contour);

/// Read a whole file. Paths are UTF-8. Returns false when it cannot be opened.
bool read_file(const std::string& path, std::vector<std::uint8_t>& bytes);

/// Write a whole file. Paths are UTF-8. Returns false on any error.
bool write_file(const std::string& path, const std::vector<std::uint8_t>& bytes);

/// True when the bytes start with the JPEG start-of-image marker.
bool is_jpeg(const std::vector<std::uint8_t>& bytes);

/// Image size stored in the JPEG frame header, or an empty size if none is found.
cv::Size jpeg_frame_size(const std::vector<std::uint8_t>& bytes);

/// Size of the image in a JPEG file that was decoded at 1/@p reduction size, from the
/// frame header; falls back to decoded * reduction when the header does not match.
cv::Size jpeg_original_size(const std::vector<std::uint8_t>& bytes, cv::Size decoded,
                            int reduction);

/// Directory and file name without extension of a UTF-8 path ("a/b/c.jpg" -> "a/b", "c").
void split_path(const std::string& path, std::string& directory, std::string& stem);

/// Create a UTF-8 directory and its parents. True when it exists afterwards.
bool make_directories(const std::string& directory);

/// Join a UTF-8 directory and file name with the platform separator.
std::string join_path(const std::string& directory, const std::string& name);

}  // namespace opencia::internal
