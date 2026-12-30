// Shape models, shape parameters and Hu-moment utilities.
#pragma once

#include <array>
#include <cstdint>
#include <opencv2/core.hpp>
#include <string>
#include <vector>

namespace opencia {

/// @brief The shape a blob is compared against.
///
/// Every shape except kAny and kTemplate fits a geometric model to the blob contour and
/// scores the blob with the intersection over union (IoU) of the blob silhouette (the blob
/// with its holes filled) and the rasterized model. The README describes each model.
enum class Shape : std::uint8_t {
    kAny = 0,        ///< Color only; every blob that passes the area filter is accepted.
    kCircle = 1,     ///< Circle with the area and center of a least-squares ellipse fit.
    kEllipse = 2,    ///< Least-squares ellipse (cv::fitEllipse).
    kTriangle = 3,   ///< Minimum enclosing triangle (cv::minEnclosingTriangle).
    kRectangle = 4,  ///< Minimum-area rotated rectangle (cv::minAreaRect).
    kPolygon = 5,    ///< Convex polygon with ShapeParams::polygon_vertices corners.
    kColorCone = 6,  ///< Upright triangle (apex up, base level), e.g. a traffic cone.
    kTemplate = 7,   ///< Any shape, matched by Hu moments against a reference.
};

/// @brief Return the lower-case name of a shape ("any", "circle", ..., "template").
const char* to_string(Shape shape);

/// @brief Parse a shape name (case-insensitive; "cone" and "color_cone" both work).
/// @return false when the name is unknown; @p shape is then unchanged.
bool parse_shape(const std::string& text, Shape& shape);

/// @brief Distance between Hu-moment vectors, identical to cv::matchShapes.
enum class HuDistanceMethod : std::uint8_t {
    kI1 = 1,  ///< Sum of |1/mA - 1/mB|, with m = sign(h) * log10|h|.
    kI2 = 2,  ///< Sum of |mA - mB|.
    kI3 = 3,  ///< Max of |mA - mB| / |mA|.
};

/// @brief The seven Hu invariants of a region (cv::HuMoments).
using HuMoments = std::array<double, 7>;

/// @brief Acceptance rules of the shape test.
///
/// Use defaults_for() to start from values that suit a shape; fields that a shape does not
/// use are ignored.
struct ShapeParams {
    Shape type = Shape::kEllipse;  ///< Shape to look for.
    /// Lowest accepted score in [0, 1]. The score is the IoU of the blob silhouette (holes
    /// filled) and the model, or 1 / (1 + Hu distance) for kTemplate.
    double min_score = 0.88;
    /// Accepted elongation, measured as long side / short side of the minimum-area rotated
    /// rectangle around the blob pixels (1 = as wide as long).
    double min_aspect_ratio = 1.0;
    double max_aspect_ratio = 3.0;  ///< Upper bound of the elongation; infinity disables it.
    /// Accepted interior angle of every corner, in degrees (kTriangle, kColorCone, kPolygon).
    double min_angle_deg = 10.0;
    double max_angle_deg = 170.0;  ///< See min_angle_deg.
    /// kColorCone only: largest allowed slope of the base edge against the image x axis.
    double max_tilt_deg = 25.0;
    /// kColorCone only: merge blobs stacked on top of each other (the colored bands of a
    /// cone between its white stripes) into one candidate before the shape test.
    bool merge_stacked_blobs = true;
    /// kColorCone only: largest vertical gap between merged bands, as a multiple of the
    /// shorter band's height.
    double max_stack_gap = 1.0;
    int polygon_vertices = 6;  ///< kPolygon only: number of corners (>= 3).
    /// kTemplate only: the 7 reference Hu moments, e.g. printed by `opencia_cli hu`.
    std::vector<double> template_hu_moments;
    HuDistanceMethod hu_method = HuDistanceMethod::kI1;  ///< kTemplate only.

    /// @brief Recommended starting values for @p shape (see the README for the table).
    static ShapeParams defaults_for(Shape shape);
};

/// @brief The geometric model fitted to a blob, in image pixel coordinates.
struct ShapeModel {
    enum class Type : std::uint8_t {
        kNone = 0,  ///< No model (kAny, kTemplate, or the fit failed).
        kEllipse,   ///< `ellipse` holds the model (circles too).
        kPolygon,   ///< `polygon` holds the corners in order.
    };
    Type type = Type::kNone;           ///< Which member below is valid.
    cv::RotatedRect ellipse;           ///< Model of kCircle and kEllipse.
    std::vector<cv::Point2f> polygon;  ///< Corners of triangle, rectangle, polygon, cone.
};

/// @brief Hu moments of the non-zero pixels of a binary image (cv::moments with
/// binaryImage = true). They do not change under translation, scaling and rotation.
HuMoments compute_hu_moments(const cv::Mat& binary_mask);

/// @brief Distance between two Hu-moment vectors with the formulas of cv::matchShapes,
/// including its rule of skipping invariants whose magnitude is below 1e-5.
/// @return 0 for identical shapes; larger is less similar.
double hu_distance(const HuMoments& a, const HuMoments& b, HuDistanceMethod method);

/// @brief Map a Hu distance to a similarity score in (0, 1]: 1 / (1 + distance).
double hu_similarity(double distance);

}  // namespace opencia
