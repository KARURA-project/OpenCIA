#include "opencia/shape.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <utility>

#include "internal.hpp"
#include "opencia/common.hpp"
#include "opencv_compat.hpp"

namespace opencia {

namespace {

constexpr double kNoLimit = std::numeric_limits<double>::infinity();

// cv::fitEllipse needs five points; the other fits are meaningless with fewer.
constexpr std::size_t kMinContourPoints = 5;

// A fitted model larger than this many image sizes is a degenerate fit. The bound also
// keeps the fixed-point rasterizer of OpenCV far away from integer overflow.
constexpr double kMaxModelExtent = 4.0;

// Sub-pixel bits for polygon rasterization (cv::fillConvexPoly shift).
constexpr int kRasterShift = 4;

// Same threshold as cv::matchShapes: invariants this small are numerical noise.
constexpr double kHuEpsilon = 1e-5;

// Smallest IoU gain an N-corner polygon must have over the best (N - 1)-corner polygon.
// Measured gains: square vs triangle 0.3, octagon vs heptagon about 0.07; a triangle with
// one rounded corner gains about 0.02 from a fourth corner.
constexpr double kMinCornerGain = 0.03;

double to_degrees(double radians) {
    return radians * 180.0 / kPi;
}

bool is_polygon_shape(Shape shape) {
    return shape == Shape::kTriangle || shape == Shape::kPolygon || shape == Shape::kColorCone;
}

bool finite_point(const cv::Point2f& point) {
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool within_extent(const cv::Point2f& point, cv::Size image_size) {
    const double limit_x = kMaxModelExtent * image_size.width;
    const double limit_y = kMaxModelExtent * image_size.height;
    return finite_point(point) && std::abs(point.x) <= limit_x && std::abs(point.y) <= limit_y;
}

// Move every edge of a convex polygon outward by `distance`. Contours run through the
// centers of the boundary pixels, so models fitted to them are half a pixel smaller than
// the blob; growing them by 0.5 px makes a perfect shape score close to 1 at any size.
std::vector<cv::Point2f> grow_polygon(const std::vector<cv::Point2f>& polygon, float distance) {
    const std::size_t count = polygon.size();
    if (count < 3) {
        return polygon;
    }
    double twice_area = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        twice_area += polygon[i].cross(polygon[(i + 1) % count]);
    }
    const float side = twice_area > 0.0 ? 1.0F : -1.0F;
    // Offset line i passes through vertex i shifted along the outward normal of edge i.
    std::vector<cv::Point2f> origins(count);
    std::vector<cv::Point2f> directions(count);
    for (std::size_t i = 0; i < count; ++i) {
        const cv::Point2f edge = polygon[(i + 1) % count] - polygon[i];
        const float length = std::hypot(edge.x, edge.y);
        const cv::Point2f normal = length > 0.0F ? cv::Point2f(edge.y, -edge.x) * (side / length)
                                                 : cv::Point2f(0.0F, 0.0F);
        origins[i] = polygon[i] + normal * distance;
        directions[i] = edge;
    }
    std::vector<cv::Point2f> grown(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t prev = (i + count - 1) % count;
        const float denominator = directions[prev].cross(directions[i]);
        if (std::abs(denominator) < 1e-6F) {
            grown[i] = origins[i];  // Collinear neighbors: shift the vertex itself.
            continue;
        }
        const float t = (origins[i] - origins[prev]).cross(directions[i]) / denominator;
        grown[i] = origins[prev] + directions[prev] * t;
    }
    return grown;
}

// Interior angle at every corner of a convex polygon must lie in [min_deg, max_deg].
bool angles_within(const std::vector<cv::Point2f>& polygon, double min_deg, double max_deg) {
    const std::size_t count = polygon.size();
    for (std::size_t i = 0; i < count; ++i) {
        const cv::Point2f& corner = polygon[i];
        const cv::Point2f to_prev = polygon[(i + count - 1) % count] - corner;
        const cv::Point2f to_next = polygon[(i + 1) % count] - corner;
        const double cross = std::abs(to_prev.cross(to_next));
        const double angle = to_degrees(std::atan2(cross, to_prev.dot(to_next)));
        if (angle < min_deg || angle > max_deg) {
            return false;
        }
    }
    return true;
}

// A traffic cone stands upright: the topmost corner is the apex and the other two corners
// form a base that is close to horizontal in the image.
bool is_upright(const std::vector<cv::Point2f>& triangle, double max_tilt_deg) {
    const auto apex =
        std::min_element(triangle.begin(), triangle.end(),
                         [](const cv::Point2f& a, const cv::Point2f& b) { return a.y < b.y; });
    std::vector<cv::Point2f> base;
    for (auto it = triangle.begin(); it != triangle.end(); ++it) {
        if (it != apex) {
            base.push_back(*it);
        }
    }
    const cv::Point2f edge = base[1] - base[0];
    const double tilt = to_degrees(std::atan2(std::abs(edge.y), std::abs(edge.x)));
    return tilt <= max_tilt_deg;
}

bool valid_ellipse(const cv::RotatedRect& ellipse, cv::Size image_size) {
    const double limit = kMaxModelExtent * std::max(image_size.width, image_size.height);
    return finite_point(ellipse.center) && std::isfinite(ellipse.size.width) &&
           std::isfinite(ellipse.size.height) && ellipse.size.width > 0.0F &&
           ellipse.size.height > 0.0F && ellipse.size.width <= limit &&
           ellipse.size.height <= limit && within_extent(ellipse.center, image_size);
}

// Reduce the convex hull to exactly `vertices` corners with the Douglas-Peucker algorithm,
// searching the smallest tolerance that gives at most that many corners.
// Move the corners of a polygon whose corners are contour points onto the intersections
// of straight lines fitted to its sides. Corners picked from the contour sit on rounded or
// noisy corners and cut them off; the line intersections recover the true corners. Each
// line is fitted to the middle 60 % of its side, away from the rounding.
std::vector<cv::Point2f> refine_corners(const std::vector<cv::Point>& contour,
                                        const std::vector<cv::Point>& corners,
                                        cv::Size image_size) {
    std::vector<int> indices;
    for (const cv::Point& corner : corners) {
        const auto it = std::find(contour.begin(), contour.end(), corner);
        if (it == contour.end()) {
            return {corners.begin(), corners.end()};
        }
        indices.push_back(static_cast<int>(it - contour.begin()));
    }
    // Walk the sides in contour order.
    std::sort(indices.begin(), indices.end());
    const int count = static_cast<int>(indices.size());
    const int total = static_cast<int>(contour.size());
    std::vector<cv::Vec4f> lines(static_cast<std::size_t>(count));
    std::vector<cv::Point> side;
    for (int i = 0; i < count; ++i) {
        const int begin = indices[i];
        const int length = (indices[(i + 1) % count] - begin + total) % total;
        const int trim = length / 5;
        side.clear();
        for (int k = trim; k <= length - trim; ++k) {
            side.push_back(contour[(begin + k) % total]);
        }
        if (side.size() < 2) {
            side = {contour[begin], contour[(begin + length) % total]};
        }
        cv::fitLine(side, lines[i], cv::DIST_L2, 0.0, 0.01, 0.01);
    }
    std::vector<cv::Point2f> refined;
    refined.reserve(lines.size());
    for (int i = 0; i < count; ++i) {
        const cv::Vec4f& a = lines[(i + count - 1) % count];
        const cv::Vec4f& b = lines[i];
        const cv::Point2f da(a[0], a[1]);
        const cv::Point2f db(b[0], b[1]);
        const cv::Point2f pa(a[2], a[3]);
        const cv::Point2f pb(b[2], b[3]);
        const float denominator = da.cross(db);
        const cv::Point2f fallback(contour[indices[i]]);
        // Nearly parallel sides (under about 3 degrees) have no stable intersection.
        if (std::abs(denominator) < 0.05F) {
            refined.push_back(fallback);
            continue;
        }
        const cv::Point2f corner = pa + da * ((pb - pa).cross(db) / denominator);
        refined.push_back(within_extent(corner, image_size) ? corner : fallback);
    }
    return refined;
}

RejectReason fit_polygon(const std::vector<cv::Point>& contour, const std::vector<cv::Point>& hull,
                         int vertices, cv::Size image_size, std::vector<cv::Point2f>& polygon) {
    const auto wanted = static_cast<std::size_t>(vertices);
    if (hull.size() < wanted) {
        return RejectReason::kVertexCount;
    }
    std::vector<cv::Point> best = hull;
    if (hull.size() > wanted) {
        best.clear();
        std::vector<cv::Point> approx;
        double low = 0.0;
        double high = cv::arcLength(hull, true);
        // 24 halvings resolve the tolerance to 1e-7 of the perimeter.
        for (int i = 0; i < 24; ++i) {
            const double mid = 0.5 * (low + high);
            cv::approxPolyDP(hull, approx, mid, true);
            if (approx.size() <= wanted) {
                high = mid;
                best = approx;
            } else {
                low = mid;
            }
        }
    }
    if (best.size() != wanted) {
        return RejectReason::kVertexCount;
    }
    polygon = refine_corners(contour, best, image_size);
    return RejectReason::kNone;
}

RejectReason fit_model(const internal::BlobView& blob, const ShapeParams& params,
                       ShapeModel& model) {
    const std::vector<cv::Point>& contour = *blob.contour;
    switch (params.type) {
        case Shape::kCircle:
        case Shape::kEllipse: {
            const cv::RotatedRect ellipse = cv::fitEllipse(contour);
            if (!valid_ellipse(ellipse, blob.image_size)) {
                return RejectReason::kFitFailed;
            }
            // +1 px: from boundary pixel centers to the pixel edges (see grow_polygon).
            model.type = ShapeModel::Type::kEllipse;
            model.ellipse = cv::RotatedRect(ellipse.center,
                                            {ellipse.size.width + 1.0F, ellipse.size.height + 1.0F},
                                            ellipse.angle);
            if (params.type == Shape::kCircle) {
                // The circle keeps the center and the area of the fitted ellipse, so any
                // elongation lowers the IoU.
                const auto diameter =
                    static_cast<float>(std::sqrt(ellipse.size.width * ellipse.size.height) + 1.0);
                model.ellipse = cv::RotatedRect(ellipse.center, {diameter, diameter}, 0.0F);
            }
            return RejectReason::kNone;
        }
        case Shape::kTriangle:
        case Shape::kColorCone: {
            std::vector<cv::Point2f> triangle;
            const double area = cv::minEnclosingTriangle(*blob.hull, triangle);
            if (triangle.size() != 3 || !(area > 0.0) || !std::isfinite(area)) {
                return RejectReason::kFitFailed;
            }
            model.type = ShapeModel::Type::kPolygon;
            model.polygon = grow_polygon(triangle, 0.5F);
            break;
        }
        case Shape::kRectangle: {
            const cv::RotatedRect rect = cv::minAreaRect(contour);
            if (!(rect.size.width > 0.0F) || !(rect.size.height > 0.0F)) {
                return RejectReason::kFitFailed;
            }
            const cv::RotatedRect grown(
                rect.center, {rect.size.width + 1.0F, rect.size.height + 1.0F}, rect.angle);
            model.type = ShapeModel::Type::kPolygon;
            model.polygon.resize(4);
            grown.points(model.polygon.data());
            break;
        }
        case Shape::kPolygon: {
            std::vector<cv::Point2f> polygon;
            const RejectReason reason = fit_polygon(
                *blob.contour, *blob.hull, params.polygon_vertices, blob.image_size, polygon);
            if (reason != RejectReason::kNone) {
                return reason;
            }
            model.type = ShapeModel::Type::kPolygon;
            model.polygon = grow_polygon(polygon, 0.5F);
            break;
        }
        case Shape::kAny:
        case Shape::kTemplate:
            return RejectReason::kFitFailed;
    }
    for (const cv::Point2f& corner : model.polygon) {
        if (!within_extent(corner, blob.image_size)) {
            return RejectReason::kFitFailed;
        }
    }
    return RejectReason::kNone;
}

// Intersection over union of the blob pixels and the rasterized model, counted inside the
// image only (a model that sticks out of the frame is not penalized for the hidden part).
double raster_iou(const internal::BlobView& blob, const ShapeModel& model, cv::Mat& canvas) {
    const cv::Rect image_rect({0, 0}, blob.image_size);
    const cv::Rect region_rect(blob.region_origin, blob.region->size());
    const cv::Rect model_rect =
        (model.type == ShapeModel::Type::kEllipse ? model.ellipse.boundingRect()
                                                  : cv::boundingRect(model.polygon)) &
        image_rect;
    const cv::Rect canvas_rect = region_rect | model_rect;
    canvas.create(canvas_rect.size(), CV_8UC1);
    canvas.setTo(0);

    const cv::Point2f shift(static_cast<float>(-canvas_rect.x), static_cast<float>(-canvas_rect.y));
    if (model.type == ShapeModel::Type::kEllipse) {
        const cv::RotatedRect local(model.ellipse.center + shift, model.ellipse.size,
                                    model.ellipse.angle);
        cv::ellipse(canvas, local, cv::Scalar(255), cv::FILLED, cv::LINE_8);
    } else {
        constexpr double kOne = 1 << kRasterShift;
        std::vector<cv::Point> corners;
        corners.reserve(model.polygon.size());
        for (const cv::Point2f& corner : model.polygon) {
            corners.emplace_back(static_cast<int>(std::lround((corner.x + shift.x) * kOne)),
                                 static_cast<int>(std::lround((corner.y + shift.y) * kOne)));
        }
        cv::fillConvexPoly(canvas, corners, cv::Scalar(255), cv::LINE_8, kRasterShift);
    }

    const cv::Rect visible = (canvas_rect & image_rect) - canvas_rect.tl();
    const int model_area = cv::countNonZero(canvas(visible));
    cv::Mat overlap;
    cv::bitwise_and(canvas(region_rect - canvas_rect.tl()), *blob.region, overlap);
    const int intersection = cv::countNonZero(overlap);
    const double union_area = static_cast<double>(blob.area) + model_area - intersection;
    return union_area > 0.0 ? intersection / union_area : 0.0;
}

// An N-corner polygon must fit clearly better than the best polygon with one corner
// fewer; otherwise a triangle with a rounded corner would pass as a quadrilateral.
bool needs_all_corners(const internal::BlobView& blob, const ShapeParams& params,
                       const internal::ShapeFit& fit, cv::Mat& canvas) {
    if (params.polygon_vertices <= 3) {
        return true;
    }
    std::vector<cv::Point2f> fewer;
    if (fit_polygon(*blob.contour, *blob.hull, params.polygon_vertices - 1, blob.image_size,
                    fewer) != RejectReason::kNone) {
        return true;
    }
    ShapeModel model;
    model.type = ShapeModel::Type::kPolygon;
    model.polygon = grow_polygon(fewer, 0.5F);
    return fit.score - raster_iou(blob, model, canvas) >= kMinCornerGain;
}

}  // namespace

const char* to_string(Shape shape) {
    switch (shape) {
        case Shape::kAny:
            return "any";
        case Shape::kCircle:
            return "circle";
        case Shape::kEllipse:
            return "ellipse";
        case Shape::kTriangle:
            return "triangle";
        case Shape::kRectangle:
            return "rectangle";
        case Shape::kPolygon:
            return "polygon";
        case Shape::kColorCone:
            return "color_cone";
        case Shape::kTemplate:
            return "template";
    }
    return "unknown";
}

bool parse_shape(const std::string& text, Shape& shape) {
    std::string key = text;
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::pair<const char*, Shape> kNames[] = {
        {"any", Shape::kAny},
        {"circle", Shape::kCircle},
        {"ellipse", Shape::kEllipse},
        {"triangle", Shape::kTriangle},
        {"rectangle", Shape::kRectangle},
        {"rect", Shape::kRectangle},
        {"polygon", Shape::kPolygon},
        {"color_cone", Shape::kColorCone},
        {"colorcone", Shape::kColorCone},
        {"cone", Shape::kColorCone},
        {"template", Shape::kTemplate},
        {"hu", Shape::kTemplate},
    };
    for (const auto& [name, value] : kNames) {
        if (key == name) {
            shape = value;
            return true;
        }
    }
    return false;
}

ShapeParams ShapeParams::defaults_for(Shape shape) {
    ShapeParams params;
    params.type = shape;
    params.max_aspect_ratio = kNoLimit;
    switch (shape) {
        case Shape::kAny:
            params.min_score = 0.0;
            break;
        case Shape::kCircle:
            // The best IoU between a square and any circle is 0.838 (and, IoU being affine
            // invariant, between a rectangle and any ellipse), while a clean disk with a
            // radius of 10 px or more scores above 0.95.
            params.min_score = 0.88;
            params.max_aspect_ratio = 1.5;
            break;
        case Shape::kEllipse:
            params.min_score = 0.88;
            params.max_aspect_ratio = 3.0;
            break;
        case Shape::kTriangle:
            params.min_score = 0.80;
            params.min_angle_deg = 10.0;
            params.max_angle_deg = 160.0;
            break;
        case Shape::kRectangle:
            params.min_score = 0.85;
            break;
        case Shape::kPolygon:
            params.min_score = 0.85;
            params.min_angle_deg = 20.0;
            params.max_angle_deg = 170.0;
            params.polygon_vertices = 6;
            break;
        case Shape::kColorCone:
            // Angle limits of the original openCIA triangle test (10 and 92 degrees).
            params.min_score = 0.75;
            params.min_angle_deg = 10.0;
            params.max_angle_deg = 92.0;
            params.max_tilt_deg = 25.0;
            break;
        case Shape::kTemplate:
            // I1 distance <= 0.25. Measured: the same shape rotated and rescaled scores
            // about 0.9, unrelated shapes about 0.4.
            params.min_score = 0.80;
            break;
    }
    return params;
}

HuMoments compute_hu_moments(const cv::Mat& binary_mask) {
    HuMoments hu{};
    if (binary_mask.empty()) {
        return hu;
    }
    cv::HuMoments(cv::moments(binary_mask, true), hu.data());
    return hu;
}

double hu_distance(const HuMoments& a, const HuMoments& b, HuDistanceMethod method) {
    // Mirrors cv::matchShapes so that thresholds from OpenCV tutorials carry over.
    double result = 0.0;
    bool any_a = false;
    bool any_b = false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double abs_a = std::abs(a[i]);
        const double abs_b = std::abs(b[i]);
        any_a = any_a || abs_a > 0.0;
        any_b = any_b || abs_b > 0.0;
        if (abs_a <= kHuEpsilon || abs_b <= kHuEpsilon) {
            continue;
        }
        const double sign_a = a[i] > 0.0 ? 1.0 : -1.0;
        const double sign_b = b[i] > 0.0 ? 1.0 : -1.0;
        const double log_a = sign_a * std::log10(abs_a);
        const double log_b = sign_b * std::log10(abs_b);
        switch (method) {
            case HuDistanceMethod::kI1:
                result += std::abs(1.0 / log_a - 1.0 / log_b);
                break;
            case HuDistanceMethod::kI2:
                result += std::abs(log_a - log_b);
                break;
            case HuDistanceMethod::kI3:
                result = std::max(result, std::abs((log_a - log_b) / log_a));
                break;
        }
    }
    if (any_a != any_b) {
        return std::numeric_limits<double>::max();
    }
    return result;
}

double hu_similarity(double distance) {
    return 1.0 / (1.0 + std::max(0.0, distance));
}

namespace internal {

double aspect_ratio_of(const std::vector<cv::Point>& contour) {
    if (contour.empty()) {
        return 1.0;
    }
    // Contour points are pixel centers; adding one pixel measures the pixel extent, so a
    // 1-pixel line has a finite ratio and a 100 x 50 blob gives exactly 2.
    const cv::RotatedRect rect = cv::minAreaRect(contour);
    const double side_a = static_cast<double>(rect.size.width) + 1.0;
    const double side_b = static_cast<double>(rect.size.height) + 1.0;
    return std::max(side_a, side_b) / std::min(side_a, side_b);
}

ShapeFit fit_shape(const BlobView& blob, const ShapeParams& params, cv::Mat& canvas) {
    ShapeFit fit;
    fit.aspect_ratio = aspect_ratio_of(*blob.contour);

    switch (params.type) {
        case Shape::kAny:
            fit.score = 1.0;
            break;
        case Shape::kTemplate: {
            HuMoments reference{};
            std::copy_n(params.template_hu_moments.begin(),
                        std::min(reference.size(), params.template_hu_moments.size()),
                        reference.begin());
            fit.score = hu_similarity(hu_distance(blob.hu, reference, params.hu_method));
            break;
        }
        default: {
            if (blob.contour->size() < kMinContourPoints) {
                fit.reason = RejectReason::kTooFewPoints;
                return fit;
            }
            fit.reason = fit_model(blob, params, fit.model);
            if (fit.reason != RejectReason::kNone) {
                fit.model = ShapeModel();
                return fit;
            }
            fit.score = raster_iou(blob, fit.model, canvas);
            break;
        }
    }

    // The score is always computed first so that debug output can show it next to the
    // rule that rejected the blob.
    if (fit.aspect_ratio < params.min_aspect_ratio || fit.aspect_ratio > params.max_aspect_ratio) {
        fit.reason = RejectReason::kAspectRatio;
    } else if (is_polygon_shape(params.type) &&
               !angles_within(fit.model.polygon, params.min_angle_deg, params.max_angle_deg)) {
        fit.reason = RejectReason::kAngle;
    } else if (params.type == Shape::kColorCone &&
               !is_upright(fit.model.polygon, params.max_tilt_deg)) {
        fit.reason = RejectReason::kOrientation;
    } else if (fit.score < params.min_score) {
        fit.reason = RejectReason::kLowScore;
    } else if (params.type == Shape::kPolygon && !needs_all_corners(blob, params, fit, canvas)) {
        fit.reason = RejectReason::kVertexCount;
    }
    return fit;
}

}  // namespace internal

}  // namespace opencia
