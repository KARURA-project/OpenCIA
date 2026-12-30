#include "opencia/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "opencia/common.hpp"

namespace opencia {

namespace {

// Rays this close to the image plane do not intersect the ground in front of the camera.
constexpr double kMinForwardComponent = 1e-6;

}  // namespace

CameraModel CameraModel::from_field_of_view(cv::Size image_size, double horizontal_fov_rad,
                                            Projection projection) {
    CameraModel camera;
    camera.projection = projection;
    camera.principal_point_px = image_center(image_size);
    const double half_width = 0.5 * image_size.width;
    const double half_fov = 0.5 * horizontal_fov_rad;
    camera.focal_length_px = projection == Projection::kPinhole ? half_width / std::tan(half_fov)
                                                                : half_width / half_fov;
    return camera;
}

bool CameraModel::is_valid() const {
    return std::isfinite(focal_length_px) && focal_length_px > 0.0 &&
           std::isfinite(principal_point_px.x) && std::isfinite(principal_point_px.y);
}

cv::Point3d CameraModel::pixel_to_ray(const cv::Point2d& pixel) const {
    const double dx = (pixel.x - principal_point_px.x) / focal_length_px;
    const double dy = (pixel.y - principal_point_px.y) / focal_length_px;
    if (projection == Projection::kPinhole) {
        const double norm = std::sqrt(dx * dx + dy * dy + 1.0);
        return {dx / norm, dy / norm, 1.0 / norm};
    }
    // Equidistant: the normalized radius is the off-axis angle itself.
    const double theta = std::sqrt(dx * dx + dy * dy);
    if (theta == 0.0) {
        return {0.0, 0.0, 1.0};
    }
    const double sin_over_r = std::sin(theta) / theta;
    return {dx * sin_over_r, dy * sin_over_r, std::cos(theta)};
}

double CameraModel::off_axis_angle(const cv::Point2d& pixel) const {
    const cv::Point3d ray = pixel_to_ray(pixel);
    return std::atan2(std::hypot(ray.x, ray.y), ray.z);
}

double CameraModel::horizontal_angle(const cv::Point2d& pixel) const {
    const cv::Point3d ray = pixel_to_ray(pixel);
    return std::atan2(ray.x, ray.z);
}

double CameraModel::vertical_angle(const cv::Point2d& pixel) const {
    const cv::Point3d ray = pixel_to_ray(pixel);
    return std::atan2(-ray.y, std::hypot(ray.x, ray.z));
}

cv::Point2d image_center(cv::Size image_size) {
    return {0.5 * (image_size.width - 1), 0.5 * (image_size.height - 1)};
}

cv::Point2d to_center_offset(const cv::Point2d& pixel, cv::Size image_size) {
    const cv::Point2d center = image_center(image_size);
    return {pixel.x - center.x, center.y - pixel.y};
}

AltitudeEstimate estimate_altitude_from_markers(const std::vector<cv::Point2d>& markers_px,
                                                double side_length, const CameraModel& camera) {
    AltitudeEstimate estimate;
    if (!camera.is_valid() || !(side_length > 0.0) || !std::isfinite(side_length)) {
        return estimate;
    }
    // Ground position of every marker divided by the unknown altitude.
    std::vector<cv::Point2d> ground;
    std::vector<int> indices;
    for (std::size_t i = 0; i < markers_px.size(); ++i) {
        const cv::Point3d ray = camera.pixel_to_ray(markers_px[i]);
        if (ray.z > kMinForwardComponent) {
            ground.emplace_back(ray.x / ray.z, ray.y / ray.z);
            indices.push_back(static_cast<int>(i));
        }
    }
    const std::size_t count = ground.size();
    if (count < 2) {
        return estimate;
    }
    // Walk around the polygon: sort the markers by angle around their centroid.
    const cv::Point2d centroid =
        std::accumulate(ground.begin(), ground.end(), cv::Point2d()) / static_cast<double>(count);
    std::vector<std::size_t> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return std::atan2(ground[a].y - centroid.y, ground[a].x - centroid.x) <
               std::atan2(ground[b].y - centroid.y, ground[b].x - centroid.x);
    });
    // Two markers form one edge; three or more form a closed polygon.
    const std::size_t edges = count == 2 ? 1 : count;
    for (std::size_t i = 0; i < edges; ++i) {
        const cv::Point2d& a = ground[order[i]];
        const cv::Point2d& b = ground[order[(i + 1) % count]];
        const double normalized_length = std::hypot(a.x - b.x, a.y - b.y);
        if (normalized_length > 0.0) {
            estimate.edge_altitudes.push_back(side_length / normalized_length);
        }
    }
    for (const std::size_t index : order) {
        estimate.order.push_back(indices[index]);
    }
    if (estimate.edge_altitudes.empty()) {
        return estimate;
    }
    std::vector<double> sorted = estimate.edge_altitudes;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t middle = sorted.size() / 2;
    estimate.altitude =
        sorted.size() % 2 == 1 ? sorted[middle] : 0.5 * (sorted[middle - 1] + sorted[middle]);
    estimate.valid = true;
    return estimate;
}

double estimate_range_from_width(double width_px, double real_width, const CameraModel& camera) {
    if (!camera.is_valid() || !(width_px > 0.0) || !(real_width > 0.0)) {
        return -1.0;
    }
    const double angle = camera.projection == Projection::kPinhole
                             ? 2.0 * std::atan(0.5 * width_px / camera.focal_length_px)
                             : width_px / camera.focal_length_px;
    if (!(angle < kPi)) {
        return -1.0;
    }
    return real_width / (2.0 * std::tan(0.5 * angle));
}

}  // namespace opencia
