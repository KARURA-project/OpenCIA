// Camera geometry: pixel to angle conversion, range and altitude from known sizes.
#pragma once

#include <cstdint>
#include <opencv2/core.hpp>
#include <vector>

namespace opencia {

/// @brief Lens projection, i.e. how the off-axis angle theta maps to the image radius r.
enum class Projection : std::uint8_t {
    kPinhole = 0,      ///< r = f * tan(theta). Ordinary (rectilinear) lenses.
    kEquidistant = 1,  ///< r = f * theta. Most fisheye lenses.
};

/// @brief Minimal intrinsic camera model without distortion terms.
///
/// The camera frame follows OpenCV: x to the right, y down, z along the optical axis.
struct CameraModel {
    Projection projection = Projection::kPinhole;  ///< Lens projection.
    double focal_length_px = 0.0;                  ///< f in pixels (> 0).
    cv::Point2d principal_point_px;                ///< Optical center in pixels.

    /// @brief Build a model from the horizontal field of view, with the optical center at
    /// the image center.
    /// @param projection Camera projection model.
    /// @param image_size Image size in pixels.
    /// @param horizontal_fov_rad Full horizontal field of view in radians.
    static CameraModel from_field_of_view(cv::Size image_size, double horizontal_fov_rad,
                                          Projection projection = Projection::kPinhole);

    /// @brief True when focal_length_px is positive and finite.
    bool is_valid() const;

    /// @brief Unit direction of the ray through @p pixel, in the camera frame.
    /// For kEquidistant, rays beyond 90 degrees have a negative z.
    cv::Point3d pixel_to_ray(const cv::Point2d& pixel) const;

    /// @brief Angle between the optical axis and the ray through @p pixel, in radians.
    double off_axis_angle(const cv::Point2d& pixel) const;

    /// @brief Horizontal angle to @p pixel in radians, positive to the right.
    /// For a forward-looking camera this is the heading correction to the target.
    double horizontal_angle(const cv::Point2d& pixel) const;

    /// @brief Vertical angle to @p pixel in radians, positive upward.
    double vertical_angle(const cv::Point2d& pixel) const;
};

/// @brief Geometric center of an image: ((width - 1) / 2, (height - 1) / 2).
cv::Point2d image_center(cv::Size image_size);

/// @brief Convert a pixel to the offset from the image center with x right and y up.
cv::Point2d to_center_offset(const cv::Point2d& pixel, cv::Size image_size);

/// @brief Result of estimate_altitude_from_markers().
struct AltitudeEstimate {
    bool valid = false;                  ///< False when fewer than two markers were usable.
    double altitude = 0;                 ///< Median of edge_altitudes, in the unit of side_length.
    std::vector<double> edge_altitudes;  ///< One estimate per polygon edge.
    std::vector<int> order;              ///< Marker indices in polygon order.
};

/// @brief Estimate the height of a downward-looking camera above flat ground from markers
/// placed at the corners of a polygon whose edges all have the same known length.
///
/// Each marker pixel gives a ray; on a plane at distance h the ray hits
/// h * (x / z, y / z). The markers are ordered by angle around their centroid, and every
/// edge between neighbors gives h = side_length / |n_i - n_j| where n = (x / z, y / z).
/// The median of the edges rejects one bad marker. Two markers give a single edge.
/// @param markers_px Marker centers in pixels (for example Detection::centroid_px).
/// @param side_length Real length of every polygon edge (the unit of the result).
/// @param camera Camera model; its optical axis must point straight down.
AltitudeEstimate estimate_altitude_from_markers(const std::vector<cv::Point2d>& markers_px,
                                                double side_length, const CameraModel& camera);

/// @brief Distance to an object of known width centered in the image.
///
/// Uses the angle subtended by @p width_px: range = real_width / (2 tan(alpha / 2)).
/// @return The range in the unit of @p real_width, or -1 for invalid input.
double estimate_range_from_width(double width_px, double real_width, const CameraModel& camera);

}  // namespace opencia
