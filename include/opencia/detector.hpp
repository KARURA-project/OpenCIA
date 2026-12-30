// Color-and-shape object detector.
#pragma once

#include <cstdint>
#include <opencv2/core.hpp>
#include <string>
#include <vector>

#include "opencia/color.hpp"
#include "opencia/common.hpp"
#include "opencia/shape.hpp"

namespace opencia {

namespace internal {
struct BlobView;
struct ShapeFit;
}  // namespace internal

/// @brief Why a detection was accepted.
enum class DetectionKind : std::uint8_t {
    kShape = 0,  ///< The blob passed the shape test.
    /// The blob failed the shape test but has at least large_area_px pixels. A target close
    /// to the camera fills the frame and is cut by the border, so its shape cannot match.
    kLargeBlob = 1,
};

/// @brief Return "shape" or "large_blob".
const char* to_string(DetectionKind kind);

/// @brief Why a candidate was rejected (kNone for accepted detections).
enum class RejectReason : std::uint8_t {
    kNone = 0,      ///< Accepted.
    kTooFewPoints,  ///< The contour is too short to fit a model.
    kFitFailed,     ///< The model fit failed or was degenerate.
    kAspectRatio,   ///< Elongation outside [min_aspect_ratio, max_aspect_ratio].
    kAngle,         ///< A corner angle outside [min_angle_deg, max_angle_deg].
    kOrientation,   ///< kColorCone: the base is tilted more than max_tilt_deg.
    kVertexCount,   ///< kPolygon: the outline cannot be reduced to polygon_vertices corners.
    kLowScore,      ///< Score below min_score.
    kDuplicate,     ///< Box lies mostly inside the box of a better-ranked detection.
    kRankedOut,     ///< Accepted by the shape test but beyond max_results.
};

/// @brief Return a short name such as "low_score".
const char* to_string(RejectReason reason);

/// @brief How accepted shape matches are ordered. Large blobs always come first.
enum class RankBy : std::uint8_t {
    kScore = 0,  ///< Best score first, then the larger area.
    kArea = 1,   ///< Largest area first, then the better score.
};

/// @brief One connected blob of the color mask and the result of its shape test.
///
/// All coordinates are pixels of the original image (before processing_scale and decode
/// reduction): x to the right, y down, pixel centers at integer coordinates.
struct Detection {
    DetectionKind kind = DetectionKind::kShape;        ///< Why it was accepted.
    Shape shape = Shape::kAny;                         ///< Shape that was tested.
    RejectReason reject_reason = RejectReason::kNone;  ///< kNone when accepted.
    int label = 0;  ///< Connected-component label in Detector::labels().
    /// Shape score in [0, 1]: IoU with the model, or Hu similarity for kTemplate; 1 for
    /// kAny. Large blobs keep the (failing) score of their shape test.
    double score = 0.0;
    /// Number of blob pixels. For a cone merged from several bands (kColorCone), area and
    /// centroid refer to the merged silhouette.
    double area_px = 0.0;
    cv::Point2d centroid_px;              ///< Center of mass of the blob pixels.
    cv::Point2d offset_px;                ///< Centroid relative to the image center, x right, y up.
    cv::Rect2d bounding_box_px;           ///< Axis-aligned box around the blob pixels.
    double aspect_ratio = 1.0;            ///< Long / short side of the minimum-area rectangle.
    double solidity = 0.0;                ///< Contour area / convex hull area.
    double circularity = 0.0;             ///< 4 pi area / perimeter^2 of the contour.
    HuMoments hu_moments{};               ///< Hu moments of the blob pixels.
    ShapeModel model;                     ///< Fitted model (type kNone if there is none).
    std::vector<cv::Point2f> contour_px;  ///< Outer contour of the blob.

    /// @brief True when the detection passed every test.
    bool accepted() const {
        return reject_reason == RejectReason::kNone;
    }
};

/// @brief Wall-clock time of each stage in milliseconds.
struct Timing {
    double decode_ms = 0.0;      ///< File read and decode (detect_file only).
    double color_ms = 0.0;       ///< Resize, HSV conversion, mask and morphology.
    double components_ms = 0.0;  ///< Connected-component labeling.
    double shapes_ms = 0.0;      ///< Contours, model fits and scores.
    double total_ms = 0.0;       ///< Whole call, except writing debug images.
};

/// @brief Everything one detector call produced.
struct DetectionResult {
    Status status = Status::kOk;        ///< kOk unless the call failed.
    std::string message;                ///< Error details when status is not kOk.
    std::string source;                 ///< Input file path, or "frame N" for in-memory images.
    cv::Size image_size;                ///< Size of the original image.
    double processing_scale = 1.0;      ///< Scale at which the image was analyzed.
    std::vector<Detection> detections;  ///< Accepted detections, best first.
    std::vector<Detection> rejected;    ///< Evaluated but rejected candidates, for tuning.
    int component_count = 0;            ///< Connected components in the mask.
    int noise_count = 0;                ///< Components smaller than min_area_px.
    int skipped_count = 0;              ///< Components not evaluated because of max_candidates.
    Timing timing;                      ///< Time spent per stage.

    /// @brief True when status is kOk.
    bool ok() const {
        return status == Status::kOk;
    }

    /// @brief The best detection, or nullptr when nothing was accepted.
    const Detection* best() const {
        return detections.empty() ? nullptr : &detections.front();
    }
};

/// @brief Console output and debug images, both controlled by one log level.
///
/// | log_level | console | images written |
/// | --- | --- | --- |
/// | kOff ... kWarn | errors / warnings | none |
/// | kInfo | one summary line per image | none |
/// | kDebug | every candidate, timing | `<stem>_opencia.jpg` (annotated) |
/// | kTrace | raw measurements | also `<stem>_mask.png`, `<stem>_cand<label>.png` |
struct DebugOptions {
    LogLevel log_level = LogLevel::kWarn;  ///< See the table above.
    /// Folder for debug images, created when missing. Empty means "next to the input file";
    /// in-memory images are then not saved, because they have no file to sit next to.
    std::string output_dir;
};

/// @brief All parameters of the detector. Area thresholds are in original-image pixels so
/// that changing processing_scale does not change their meaning.
struct DetectorParams {
    ColorFilter color;  ///< Pixel selection.
    ShapeParams shape;  ///< Shape test.
    /// Analyze the image at this scale (0 < scale <= 1). 0.5 halves width and height and
    /// is about four times faster. JPEG files are then decoded directly at reduced size.
    double processing_scale = 1.0;
    double min_area_px = 50.0;  ///< Blobs with fewer pixels are noise.
    /// Blobs with at least this many pixels are accepted even when their shape test fails
    /// (a close target is usually cut by the image border); they come first in the
    /// results as DetectionKind::kLargeBlob. 0 disables the rule.
    double large_area_px = 0.0;
    int max_candidates = 10;          ///< Only the largest blobs are shape-tested.
    int max_results = 1;              ///< Maximum number of accepted detections returned.
    RankBy rank_by = RankBy::kScore;  ///< Order of the accepted detections.
    /// Non-maximum suppression, as in YOLO: an accepted detection whose bounding box lies
    /// inside the box of a better-ranked one by more than this fraction of the smaller box
    /// is rejected as a duplicate (e.g. the inner and outer stroke of a drawn outline).
    /// 1 disables it.
    double max_box_overlap = 0.5;
    DebugOptions debug;  ///< Logging and debug images.

    /// @brief Check every field.
    /// @return An empty string when the parameters are valid, otherwise what is wrong.
    std::string validate() const;
};

/// @brief Detects colored objects of a given shape.
///
/// The detector keeps its working buffers between calls, so reuse one instance for a
/// stream of frames. An instance is not thread-safe; use one per thread.
///
/// Pipeline: (1) optional downscale, (2) BGR to HSV, (3) mask from the HSV ranges,
/// (4) optional opening/closing, (5) connected components, (6) area filter,
/// (7) shape test of the largest max_candidates blobs, (8) ranking.
class Detector {
   public:
    /// @brief Create a detector with default parameters (red ellipses).
    Detector();

    /// @brief Create a detector with @p params. Invalid parameters are reported by detect().
    explicit Detector(DetectorParams params);

    /// @brief The current parameters.
    const DetectorParams& params() const {
        return params_;
    }

    /// @brief Replace the parameters. Takes effect at the next call.
    void set_params(const DetectorParams& params) {
        params_ = params;
    }

    /// @brief Detect objects in an in-memory image.
    /// @param image CV_8UC3 (BGR) or CV_8UC4 (BGRA) image.
    DetectionResult detect(const cv::Mat& image);

    /// @brief Read an image file and detect objects in it. Paths are UTF-8 on every platform.
    DetectionResult detect_file(const std::string& path);

    /// @brief Run only the shape stages on a ready-made binary mask (non-zero = foreground),
    /// e.g. from background subtraction or adaptive thresholding. The color filter, its
    /// morphology and processing_scale are not applied.
    DetectionResult detect_mask(const cv::Mat& mask);

    /// @brief Binary mask of the last call, at processing resolution.
    const cv::Mat& mask() const {
        return mask_;
    }

    /// @brief Connected-component labels (CV_32S) of the last call, at processing resolution.
    const cv::Mat& labels() const {
        return labels_;
    }

   private:
    struct ScaleMap;

    cv::Mat process_bgr(const cv::Mat& bgr, const ScaleMap& map, const std::string& stem,
                        DetectionResult& result);
    void analyze_mask(const ScaleMap& map, const std::string& stem, DetectionResult& result);
    cv::Rect component_box(int label) const;
    std::vector<std::vector<int>> group_stacked_blobs(const std::vector<int>& labels) const;
    Detection evaluate(const std::vector<int>& members, const ScaleMap& map,
                       const std::string& stem);
    void save_candidate_image(const internal::BlobView& blob, const internal::ShapeFit& fit,
                              const std::string& stem, int label) const;
    void report(const cv::Mat& debug_image, const std::string& stem,
                const DetectionResult& result) const;

    DetectorParams params_;
    std::uint64_t frame_counter_ = 0;
    std::string debug_directory_;  // Where this call writes debug images ("" = nowhere).
    cv::Mat bgra_converted_;       // BGR copy of a BGRA input.
    cv::Mat resized_;              // Downscaled input.
    cv::Mat hsv_;                  // HSV image.
    cv::Mat mask_;                 // Binary mask.
    cv::Mat labels_;               // Component labels.
    cv::Mat stats_;                // Component statistics.
    cv::Mat centroids_;            // Component centroids.
    cv::Mat region_;               // Scratch mask of one component.
    cv::Mat canvas_;               // Scratch raster of one model.
    std::vector<std::vector<cv::Point>> contours_;  // Scratch contours.
    std::vector<cv::Point> hull_;                   // Scratch convex hull.
};

/// @brief One-shot convenience wrapper: Detector(params).detect(image).
DetectionResult detect(const cv::Mat& image, const DetectorParams& params);

/// @brief One-shot convenience wrapper: Detector(params).detect_file(path).
DetectionResult detect_file(const std::string& path, const DetectorParams& params);

}  // namespace opencia
