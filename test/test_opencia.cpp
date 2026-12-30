// Unit tests of openCIA on synthetic images. No test framework is needed, so the tests
// build anywhere OpenCV builds; CTest runs this executable and checks its exit code.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <string>
#include <vector>

#include "internal.hpp"
#include "opencia/opencia.hpp"
#include "opencv_compat.hpp"

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        ++g_checks;                                                                         \
        if (!(condition)) {                                                                 \
            ++g_failures;                                                                   \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #condition "\n"; \
        }                                                                                   \
    } while (false)

#define CHECK_NEAR(actual, expected, tolerance)                                                   \
    do {                                                                                          \
        ++g_checks;                                                                               \
        const double actual_value = (actual);                                                     \
        const double expected_value = (expected);                                                 \
        if (!(std::abs(actual_value - expected_value) <= (tolerance))) {                          \
            ++g_failures;                                                                         \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK_NEAR failed: " #actual " = "     \
                      << actual_value << ", expected " << expected_value << " +- " << (tolerance) \
                      << "\n";                                                                    \
        }                                                                                         \
    } while (false)

using opencia::DetectionResult;
using opencia::DetectorParams;
using opencia::Shape;

const cv::Scalar kRed(30, 20, 220);      // BGR; HSV hue ~178 (wraps), s ~232.
const cv::Scalar kOrange(0, 120, 255);   // BGR; HSV hue ~14.
const cv::Scalar kWhite(255, 255, 255);  // Not red and not orange.
const cv::Scalar kBackground(90, 110, 100);

std::filesystem::path temp_dir() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "opencia_test";
    std::filesystem::create_directories(dir);
    return dir;
}

// Gray-green background with mild noise so that nothing is perfectly clean.
cv::Mat make_scene(cv::Size size = {800, 600}) {
    cv::Mat image(size, CV_8UC3, kBackground);
    cv::Mat noise(size, CV_8UC3);
    cv::RNG rng(12345);
    // Explicit per-channel scalars: OpenCV 5.0.0 reads uninitialized memory when plain
    // numbers are passed for a 3-channel image.
    rng.fill(noise, cv::RNG::NORMAL, cv::Scalar::all(0), cv::Scalar::all(6));
    image += noise;
    return image;
}

void fill_polygon(cv::Mat& image, const std::vector<cv::Point>& points, const cv::Scalar& color) {
    cv::fillPoly(image, std::vector<std::vector<cv::Point>>{points}, color, cv::LINE_8);
}

DetectorParams params_for(Shape shape, int max_results = 10) {
    DetectorParams params;
    params.shape = opencia::ShapeParams::defaults_for(shape);
    params.max_results = max_results;
    params.debug.log_level = opencia::LogLevel::kOff;
    return params;
}

bool near_point(const cv::Point2d& actual, const cv::Point2d& expected, double tolerance) {
    return std::hypot(actual.x - expected.x, actual.y - expected.y) <= tolerance;
}

// ---------------------------------------------------------------------------------------

void test_hsv_range() {
    const opencia::HsvRange red = opencia::presets::red();
    CHECK(red.wraps_hue());
    CHECK(red.is_valid());
    CHECK(red.contains(cv::Vec3b(175, 200, 200)));
    CHECK(red.contains(cv::Vec3b(5, 200, 200)));
    CHECK(!red.contains(cv::Vec3b(90, 200, 200)));
    CHECK(!red.contains(cv::Vec3b(5, 20, 200)));

    cv::Mat hsv(1, 4, CV_8UC3);
    hsv.at<cv::Vec3b>(0, 0) = {175, 200, 200};
    hsv.at<cv::Vec3b>(0, 1) = {5, 200, 200};
    hsv.at<cv::Vec3b>(0, 2) = {90, 200, 200};
    hsv.at<cv::Vec3b>(0, 3) = {100, 200, 200};
    cv::Mat mask;
    opencia::make_color_mask(hsv, {red}, mask);
    CHECK(mask.at<uchar>(0, 0) == 255);
    CHECK(mask.at<uchar>(0, 1) == 255);
    CHECK(mask.at<uchar>(0, 2) == 0);
    // A union of ranges.
    opencia::make_color_mask(hsv, {red, opencia::HsvRange{95, 105, 0, 255, 0, 255}}, mask);
    CHECK(mask.at<uchar>(0, 3) == 255);
    CHECK(mask.at<uchar>(0, 2) == 0);

    opencia::HsvRange preset;
    CHECK(opencia::presets::find("Orange", preset));
    CHECK(preset.h_min == opencia::presets::orange().h_min);
    CHECK(!opencia::presets::find("purple", preset));
}

void test_suggest_hsv_range() {
    const opencia::HsvRange wrap =
        opencia::suggest_hsv_range({{178, 200, 150}, {3, 220, 160}}, 5, 20);
    CHECK(wrap.wraps_hue());
    CHECK(wrap.h_min == 173);
    CHECK(wrap.h_max == 8);
    CHECK(wrap.s_min == 180 && wrap.s_max == 240);
    CHECK(wrap.v_min == 130 && wrap.v_max == 180);

    const opencia::HsvRange plain =
        opencia::suggest_hsv_range({{50, 100, 100}, {60, 110, 120}}, 5, 0);
    CHECK(!plain.wraps_hue());
    CHECK(plain.h_min == 45 && plain.h_max == 65);

    const opencia::HsvRange everything =
        opencia::suggest_hsv_range({{0, 0, 0}, {90, 255, 255}}, 50, 0);
    CHECK(everything.h_min == 0 && everything.h_max == 179);
    CHECK(opencia::suggest_hsv_range({}).h_max == 179);

    const int small = std::numeric_limits<int>::min();
    const int large = std::numeric_limits<int>::max();
    const auto exact = opencia::suggest_hsv_range({{32, 80, 140}}, small, small);
    CHECK(exact.h_min == 32 && exact.h_max == 32);
    CHECK(exact.s_min == 80 && exact.s_max == 80);
    CHECK(exact.v_min == 140 && exact.v_max == 140);
    const auto full = opencia::suggest_hsv_range({{32, 80, 140}}, large, large);
    CHECK(full.h_min == 0 && full.h_max == 179);
    CHECK(full.s_min == 0 && full.s_max == 255);
    CHECK(full.v_min == 0 && full.v_max == 255);
}

void test_mean_brightness() {
    cv::Mat image(37, 53, CV_8UC3);
    cv::randu(image, cv::Scalar::all(0), cv::Scalar::all(256));
    cv::Mat hsv;
    cv::cvtColor(image, hsv, cv::COLOR_BGR2HSV);
    const double expected = cv::mean(hsv)[2];
    CHECK_NEAR(opencia::mean_brightness(image), expected, 1e-9);
    cv::Mat bgra;
    cv::cvtColor(image, bgra, cv::COLOR_BGR2BGRA);
    CHECK_NEAR(opencia::mean_brightness(bgra), expected, 1e-9);
    CHECK(opencia::mean_brightness(cv::Mat()) < 0.0);
}

void test_circle() {
    cv::Mat scene = make_scene();
    cv::circle(scene, {200, 150}, 40, kRed, cv::FILLED, cv::LINE_8);
    cv::rectangle(scene, cv::Rect(420, 110, 80, 80), kRed, cv::FILLED);        // Square.
    cv::ellipse(scene, {200, 420}, {90, 30}, 20.0, 0, 360, kRed, cv::FILLED);  // Elongated.
    cv::circle(scene, {650, 450}, 40, kWhite, cv::FILLED);                     // Wrong color.

    const DetectionResult result = opencia::detect(scene, params_for(Shape::kCircle));
    CHECK(result.ok());
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        const opencia::Detection& best = result.detections.front();
        CHECK(near_point(best.centroid_px, {200, 150}, 0.5));
        CHECK(best.score > 0.95);
        CHECK_NEAR(best.area_px, CV_PI * 40 * 40, 0.03 * CV_PI * 40 * 40);
        CHECK(best.model.type == opencia::ShapeModel::Type::kEllipse);
        CHECK_NEAR(best.model.ellipse.size.width, 81.0, 2.0);
        CHECK(best.bounding_box_px.width == 81.0);
        // Offset convention of the original openCIA: x right, y up from the center.
        CHECK_NEAR(best.offset_px.x, 200 - 399.5, 0.5);
        CHECK_NEAR(best.offset_px.y, 299.5 - 150, 0.5);
    }
    CHECK(result.rejected.size() == 2);
}

void test_ellipse_and_ranking() {
    cv::Mat scene = make_scene();
    const std::vector<cv::Point> centers = {{150, 150}, {600, 160}, {170, 450}, {610, 440}};
    const std::vector<cv::Size> axes = {{60, 30}, {45, 35}, {40, 20}, {30, 25}};
    for (std::size_t i = 0; i < centers.size(); ++i) {
        cv::ellipse(scene, centers[i], axes[i], 30.0 * static_cast<double>(i), 0, 360, kRed,
                    cv::FILLED);
    }
    cv::rectangle(scene, cv::Rect(360, 280, 100, 40), kRed, cv::FILLED);  // Not an ellipse.

    DetectorParams params = params_for(Shape::kEllipse, 4);  // Old QUAD_ELLIPSE behavior.
    params.rank_by = opencia::RankBy::kArea;
    const DetectionResult result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 4);
    if (result.detections.size() == 4) {
        CHECK(near_point(result.detections[0].centroid_px, centers[0], 0.5));  // Largest first.
        CHECK(near_point(result.detections[3].centroid_px, centers[3], 0.5));
        for (const opencia::Detection& detection : result.detections) {
            CHECK(detection.score > 0.93);
        }
        CHECK_NEAR(result.detections[0].aspect_ratio, 2.0, 0.1);
    }
    bool rectangle_rejected = false;
    for (const opencia::Detection& rejected : result.rejected) {
        rectangle_rejected =
            rectangle_rejected || near_point(rejected.centroid_px, {409.5, 299.5}, 1.0);
    }
    CHECK(rectangle_rejected);

    params.max_results = 2;
    const DetectionResult limited = opencia::detect(scene, params);
    CHECK(limited.detections.size() == 2);
    int ranked_out = 0;
    for (const opencia::Detection& rejected : limited.rejected) {
        ranked_out += rejected.reject_reason == opencia::RejectReason::kRankedOut ? 1 : 0;
    }
    CHECK(ranked_out == 2);

    params.shape.max_aspect_ratio = 1.5;  // Only the rounder ellipses remain.
    params.max_results = 10;
    CHECK(opencia::detect(scene, params).detections.size() == 2);
}

void test_triangle() {
    cv::Mat scene = make_scene();
    fill_polygon(scene, {{100, 300}, {300, 300}, {180, 120}}, kRed);
    cv::circle(scene, {500, 200}, 60, kRed, cv::FILLED);
    cv::rectangle(scene, cv::Rect(450, 380, 120, 120), kRed, cv::FILLED);
    fill_polygon(scene, {{100, 500}, {400, 500}, {390, 470}}, kRed);  // Sliver: 5.7 deg corner.

    const DetectionResult result = opencia::detect(scene, params_for(Shape::kTriangle));
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        const opencia::Detection& best = result.detections.front();
        CHECK(near_point(best.centroid_px, {580.0 / 3.0, 720.0 / 3.0}, 1.0));
        CHECK(best.score > 0.93);
        CHECK(best.model.polygon.size() == 3);
    }
    bool sliver_rejected_by_angle = false;
    for (const opencia::Detection& rejected : result.rejected) {
        if (rejected.reject_reason == opencia::RejectReason::kAngle) {
            sliver_rejected_by_angle = true;
        }
    }
    CHECK(sliver_rejected_by_angle);
}

void test_rectangle() {
    cv::Mat scene = make_scene();
    const cv::RotatedRect rotated({250, 200}, {200, 80}, 25.0F);
    cv::Point2f corners[4];
    rotated.points(corners);
    fill_polygon(scene, {corners[0], corners[1], corners[2], corners[3]}, kRed);
    cv::circle(scene, {600, 400}, 70, kRed, cv::FILLED);

    DetectorParams params = params_for(Shape::kRectangle);
    DetectionResult result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        CHECK(near_point(result.detections.front().centroid_px, {250, 200}, 1.0));
        CHECK(result.detections.front().score > 0.95);
        CHECK_NEAR(result.detections.front().aspect_ratio, 2.5, 0.1);
    }
    // A square detector: limit the elongation.
    params.shape.max_aspect_ratio = 1.2;
    result = opencia::detect(scene, params);
    CHECK(result.detections.empty());
}

void test_polygon() {
    cv::Mat scene = make_scene();
    std::vector<cv::Point> hexagon;
    std::vector<cv::Point> octagon;
    for (int i = 0; i < 6; ++i) {
        const double angle = i * CV_PI / 3.0;
        hexagon.emplace_back(cvRound(200 + 80 * std::cos(angle)),
                             cvRound(200 + 80 * std::sin(angle)));
    }
    for (int i = 0; i < 8; ++i) {
        const double angle = (i + 0.5) * CV_PI / 4.0;
        octagon.emplace_back(cvRound(560 + 90 * std::cos(angle)),
                             cvRound(400 + 90 * std::sin(angle)));
    }
    fill_polygon(scene, hexagon, kRed);
    fill_polygon(scene, octagon, kRed);
    cv::rectangle(scene, cv::Rect(500, 80, 120, 120), kRed, cv::FILLED);

    DetectorParams params = params_for(Shape::kPolygon);
    params.shape.polygon_vertices = 6;
    DetectionResult result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        CHECK(near_point(result.detections.front().centroid_px, {200, 200}, 1.5));
        CHECK(result.detections.front().model.polygon.size() == 6);
    }
    params.shape.polygon_vertices = 8;  // Stop-sign shape.
    result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        CHECK(near_point(result.detections.front().centroid_px, {560, 400}, 1.5));
    }
    params.shape.polygon_vertices = 4;
    result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        CHECK(near_point(result.detections.front().centroid_px, {559.5, 139.5}, 1.0));
    }
}

void test_polygon_corners_and_duplicates() {
    // A triangle with rounded corners (a smaller triangle dilated by a 15 px disk) must not
    // pass as a quadrilateral: a fourth corner barely improves the fit.
    cv::Mat scene = make_scene();
    cv::Mat rounded(scene.size(), CV_8UC1, cv::Scalar(0));
    fill_polygon(rounded, {{140, 390}, {300, 390}, {220, 210}}, cv::Scalar(255));
    cv::dilate(rounded, rounded, cv::getStructuringElement(cv::MORPH_ELLIPSE, {31, 31}));
    scene.setTo(kRed, rounded);
    DetectorParams params = params_for(Shape::kPolygon);
    params.shape.polygon_vertices = 4;
    DetectionResult result = opencia::detect(scene, params);
    CHECK(result.detections.empty());
    params.shape.polygon_vertices = 3;
    CHECK(opencia::detect(scene, params).detections.size() == 1);

    // Two nested strokes of one drawn square: one detection, one duplicate.
    cv::Mat outline = make_scene();
    cv::rectangle(outline, cv::Rect(300, 150, 200, 200), kRed, 12);
    cv::rectangle(outline, cv::Rect(330, 180, 140, 140), kRed, 8);
    params = params_for(Shape::kRectangle);
    result = opencia::detect(outline, params);
    CHECK(result.detections.size() == 1);
    int duplicates = 0;
    for (const opencia::Detection& rejected : result.rejected) {
        duplicates += rejected.reject_reason == opencia::RejectReason::kDuplicate ? 1 : 0;
    }
    CHECK(duplicates == 1);
    params.max_box_overlap = 1.0;  // Suppression off.
    CHECK(opencia::detect(outline, params).detections.size() == 2);
}

void draw_cone(cv::Mat& image, cv::Point base_center, int width, int height, bool upside_down) {
    const int sign = upside_down ? 1 : -1;
    const cv::Point apex(base_center.x, base_center.y + sign * height);
    fill_polygon(image,
                 {{base_center.x - width / 2, base_center.y},
                  {base_center.x + width / 2, base_center.y},
                  apex},
                 kOrange);
    // White reflective stripes split the orange body into separate blobs.
    for (const double level : {0.35, 0.65}) {
        const int y = base_center.y + static_cast<int>(sign * height * level);
        cv::rectangle(image, cv::Rect(base_center.x - width, y - 5, 2 * width, 10), kWhite,
                      cv::FILLED);
    }
    // Stripes over the background are not part of the cone.
    cv::Mat roi = image(cv::Rect(base_center.x - width, 0, width / 2, image.rows));
    roi.setTo(kBackground);
    cv::Mat roi2 = image(cv::Rect(base_center.x + width / 2 + 1, 0, width / 2, image.rows));
    roi2.setTo(kBackground);
}

void test_color_cone() {
    cv::Mat scene = make_scene({900, 600});
    draw_cone(scene, {220, 520}, 160, 360, false);
    draw_cone(scene, {660, 80}, 160, 360, true);

    DetectorParams params = params_for(Shape::kColorCone);
    params.color.ranges = {opencia::presets::orange()};
    const auto whole_cone_found = [](const DetectionResult& result) {
        for (const opencia::Detection& detection : result.detections) {
            if (detection.area_px > 25000 && near_point(detection.centroid_px, {220, 400}, 4.0)) {
                return true;
            }
        }
        return false;
    };
    // Without merging or closing, each orange band is its own blob.
    params.shape.merge_stacked_blobs = false;
    CHECK(!whole_cone_found(opencia::detect(scene, params)));
    // A closing wider than the 10-pixel stripes joins the bands...
    params.color.close_kernel_px = 15;
    CHECK(whole_cone_found(opencia::detect(scene, params)));
    // ...and so does band merging, which does not depend on the stripe size in pixels.
    params.color.close_kernel_px = 0;
    params.shape.merge_stacked_blobs = true;
    DetectionResult result = opencia::detect(scene, params);
    CHECK(whole_cone_found(result));
    CHECK(result.detections.size() == 1);
    // The upside-down cone (apex at y = 440) must not be accepted, whole or in pieces.
    for (const opencia::Detection& detection : result.detections) {
        CHECK(detection.centroid_px.x < 450);
    }
    CHECK(result.rejected.size() >= 1);
}

std::vector<cv::Point> l_shape(cv::Point origin, double scale, double angle_deg) {
    const std::vector<cv::Point2d> base = {{0, 0}, {40, 0}, {40, 10}, {12, 10}, {12, 60}, {0, 60}};
    const double angle = angle_deg * CV_PI / 180.0;
    std::vector<cv::Point> points;
    for (const cv::Point2d& p : base) {
        const double x = scale * (p.x * std::cos(angle) - p.y * std::sin(angle));
        const double y = scale * (p.x * std::sin(angle) + p.y * std::cos(angle));
        points.emplace_back(cvRound(origin.x + x), cvRound(origin.y + y));
    }
    return points;
}

void test_template() {
    // Learn the reference from one L shape, find a rotated and scaled copy.
    cv::Mat reference(200, 200, CV_8UC1, cv::Scalar(0));
    fill_polygon(reference, l_shape({60, 40}, 2.0, 0.0), cv::Scalar(255));
    const opencia::HuMoments hu = opencia::compute_hu_moments(reference);

    cv::Mat scene = make_scene();
    fill_polygon(scene, l_shape({200, 150}, 3.0, 35.0), kRed);
    cv::rectangle(scene, cv::Rect(500, 300, 150, 60), kRed, cv::FILLED);
    cv::circle(scene, {600, 120}, 60, kRed, cv::FILLED);

    DetectorParams params = params_for(Shape::kTemplate);
    params.shape.template_hu_moments.assign(hu.begin(), hu.end());
    const DetectionResult result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        CHECK(result.detections.front().score > 0.85);
        CHECK(result.detections.front().bounding_box_px.x < 200);
    }
    // Without a reference the parameters are invalid.
    params.shape.template_hu_moments.clear();
    CHECK(opencia::detect(scene, params).status == opencia::Status::kInvalidParams);
}

void test_hu_distance_matches_opencv() {
    cv::Mat a(160, 160, CV_8UC1, cv::Scalar(0));
    cv::Mat b(160, 160, CV_8UC1, cv::Scalar(0));
    fill_polygon(a, l_shape({40, 30}, 1.5, 10.0), cv::Scalar(255));
    cv::ellipse(b, {80, 80}, {50, 25}, 30, 0, 360, cv::Scalar(255), cv::FILLED);
    const opencia::HuMoments hu_a = opencia::compute_hu_moments(a);
    const opencia::HuMoments hu_b = opencia::compute_hu_moments(b);
    // cv::matchShapes on images uses intensity-weighted moments, and Hu invariants depend
    // on the intensity scale, so give it 0/1 images to get the binary moments.
    const cv::Mat a01 = a / 255;
    const cv::Mat b01 = b / 255;
    for (const auto method : {opencia::HuDistanceMethod::kI1, opencia::HuDistanceMethod::kI2,
                              opencia::HuDistanceMethod::kI3}) {
        const double expected = cv::matchShapes(a01, b01, static_cast<int>(method), 0.0);
        CHECK_NEAR(opencia::hu_distance(hu_a, hu_b, method), expected, 1e-9 + 1e-9 * expected);
    }
    CHECK_NEAR(opencia::hu_distance(hu_a, hu_a, opencia::HuDistanceMethod::kI2), 0.0, 1e-12);
    CHECK_NEAR(opencia::hu_similarity(0.0), 1.0, 1e-12);
}

void test_large_blob_and_any() {
    cv::Mat scene = make_scene();
    cv::rectangle(scene, cv::Rect(0, 300, 700, 300), kRed, cv::FILLED);  // Cut by the border.
    cv::circle(scene, {650, 120}, 50, kRed, cv::FILLED);

    DetectorParams params = params_for(Shape::kCircle);
    params.large_area_px = 100000;
    DetectionResult result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 2);
    if (result.detections.size() == 2) {
        CHECK(result.detections[0].kind == opencia::DetectionKind::kLargeBlob);
        CHECK(result.detections[0].score < 0.88);  // The failed shape score is kept.
        CHECK(result.detections[1].kind == opencia::DetectionKind::kShape);
    }
    // A large blob that passes the shape test is a normal shape match.
    params.large_area_px = 5000;
    result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 2);
    if (result.detections.size() == 2) {
        CHECK(result.detections[1].kind == opencia::DetectionKind::kShape);
        CHECK(result.detections[1].area_px < 10000);
    }

    params = params_for(Shape::kAny);
    params.min_area_px = 8000;  // The circle (7850 px) is noise now.
    params.max_results = 10;
    result = opencia::detect(scene, params);
    CHECK(result.detections.size() == 1);
    CHECK(result.noise_count >= 1);
}

void test_processing_scale_and_mask() {
    cv::Mat scene = make_scene({1600, 1200});
    cv::circle(scene, {500, 400}, 120, kRed, cv::FILLED);
    DetectorParams params = params_for(Shape::kCircle);
    params.min_area_px = 200;
    const DetectionResult full = opencia::detect(scene, params);
    params.processing_scale = 0.25;
    const DetectionResult quarter = opencia::detect(scene, params);
    CHECK(full.detections.size() == 1 && quarter.detections.size() == 1);
    if (!full.detections.empty() && !quarter.detections.empty()) {
        CHECK(near_point(quarter.detections[0].centroid_px, full.detections[0].centroid_px, 1.0));
        CHECK_NEAR(quarter.detections[0].area_px, full.detections[0].area_px,
                   0.02 * full.detections[0].area_px);
        CHECK(quarter.image_size == scene.size());
        CHECK_NEAR(quarter.processing_scale, 0.25, 1e-9);
    }

    opencia::Detector detector(params_for(Shape::kCircle));
    cv::Mat mask(300, 300, CV_8UC1, cv::Scalar(0));
    cv::circle(mask, {150, 150}, 50, cv::Scalar(1), cv::FILLED);  // Any non-zero value.
    const DetectionResult from_mask = detector.detect_mask(mask);
    CHECK(from_mask.detections.size() == 1);
    CHECK(cv::countNonZero(detector.mask()) == cv::countNonZero(mask));
}

void test_file_input_and_reduced_jpeg() {
    cv::Mat scene = make_scene({1600, 1200});
    cv::circle(scene, {640, 480}, 150, kRed, cv::FILLED);
    const std::string path = (temp_dir() / "circle scene.jpg").string();  // Space on purpose.
    CHECK(opencia::save_image(path, scene) == opencia::Status::kOk);

    std::vector<std::uint8_t> bytes;
    CHECK(opencia::internal::read_file(path, bytes));
    CHECK(opencia::internal::is_jpeg(bytes));
    CHECK(opencia::internal::jpeg_frame_size(bytes) == cv::Size(1600, 1200));

    opencia::LoadedImage loaded;
    CHECK(opencia::load_image(path, loaded, 4) == opencia::Status::kOk);
    CHECK(loaded.image.size() == cv::Size(400, 300));
    CHECK(loaded.original_size == cv::Size(1600, 1200));

    DetectorParams params = params_for(Shape::kCircle);
    params.processing_scale = 0.25;  // Decoded directly at 1/4 size.
    const DetectionResult result = opencia::detect_file(path, params);
    CHECK(result.ok());
    CHECK(result.image_size == cv::Size(1600, 1200));
    CHECK(result.detections.size() == 1);
    if (!result.detections.empty()) {
        CHECK(near_point(result.detections[0].centroid_px, {640, 480}, 2.0));
    }

    const DetectionResult missing =
        opencia::detect_file((temp_dir() / "missing.jpg").string(), params);
    CHECK(missing.status == opencia::Status::kFileNotFound);
    const std::string text_path = (temp_dir() / "not_an_image.jpg").string();
    CHECK(opencia::internal::write_file(text_path, {'h', 'e', 'l', 'l', 'o'}));
    CHECK(opencia::detect_file(text_path, params).status == opencia::Status::kDecodeFailed);

    const std::string empty_path = (temp_dir() / "empty.jpg").string();
    CHECK(opencia::internal::write_file(empty_path, {}));
    CHECK(opencia::detect_file(empty_path, params).status == opencia::Status::kDecodeFailed);
    // A directory is not a readable file. This used to throw std::bad_alloc on Linux.
    const std::string directory = temp_dir().string();
    CHECK(opencia::detect_file(directory, params).status == opencia::Status::kFileNotFound);
    CHECK(opencia::load_image(directory, loaded) == opencia::Status::kFileNotFound);
    CHECK(opencia::load_params(directory, params) == opencia::Status::kFileNotFound);
    CHECK(opencia::save_params(directory, params) == opencia::Status::kWriteFailed);
#ifdef __linux__
    // Writes to this device fail with ENOSPC even if opening it succeeds.
    std::error_code ec;
    if (std::filesystem::is_character_file("/dev/full", ec)) {
        CHECK(opencia::save_params("/dev/full", params) == opencia::Status::kWriteFailed);
    }
#endif
}

void test_invalid_input() {
    DetectorParams params = params_for(Shape::kEllipse);
    CHECK(opencia::detect(cv::Mat(), params).status == opencia::Status::kEmptyImage);
    CHECK(opencia::detect(cv::Mat(10, 10, CV_32FC3), params).status ==
          opencia::Status::kUnsupportedImage);
    params.processing_scale = 0.0;
    CHECK(opencia::detect(make_scene(), params).status == opencia::Status::kInvalidParams);
    params = params_for(Shape::kEllipse);
    params.color.ranges = {opencia::HsvRange{0, 179, 200, 100, 0, 255}};  // s_min > s_max.
    CHECK(!params.validate().empty());
    params = params_for(Shape::kEllipse);
    params.shape.min_score = 1.5;
    CHECK(!params.validate().empty());
    CHECK(params_for(Shape::kColorCone).validate().empty());

    // Nothing in the image: OK with no detections.
    const DetectionResult empty = opencia::detect(make_scene(), params_for(Shape::kEllipse));
    CHECK(empty.ok() && empty.detections.empty() && empty.best() == nullptr);
}

void test_params_round_trip() {
    DetectorParams params = params_for(Shape::kTemplate, 3);
    params.color.ranges = {opencia::presets::red(), opencia::presets::blue()};
    params.color.close_kernel_px = 9;
    params.processing_scale = 0.5;
    params.large_area_px = 12345;
    params.rank_by = opencia::RankBy::kArea;
    params.max_box_overlap = 0.25;
    params.shape.template_hu_moments = {1e-3, 2e-7, -3e-11, 4e-12, 5e-20, -6e-15, 7e-21};
    params.shape.hu_method = opencia::HuDistanceMethod::kI3;
    params.debug.log_level = opencia::LogLevel::kDebug;
    params.debug.output_dir = "out dir";
    for (const char* name : {"params.yaml", "params.json", "params.xml"}) {
        const std::string path = (temp_dir() / name).string();
        CHECK(opencia::save_params(path, params) == opencia::Status::kOk);
        std::vector<std::uint8_t> saved;
        CHECK(opencia::internal::read_file(path, saved));
        CHECK(!saved.empty() && saved[0] != '%');  // No OpenCV "%YAML:1.0" directive.
        DetectorParams loaded;
        std::string error;
        CHECK(opencia::load_params(path, loaded, &error) == opencia::Status::kOk);
        CHECK(error.empty());
        CHECK(loaded.color.ranges.size() == 2);
        CHECK(loaded.color.ranges[1].h_min == opencia::presets::blue().h_min);
        CHECK(loaded.color.close_kernel_px == 9);
        CHECK(loaded.shape.type == Shape::kTemplate);
        CHECK(std::isinf(loaded.shape.max_aspect_ratio));
        CHECK(loaded.shape.template_hu_moments.size() == 7);
        CHECK_NEAR(loaded.shape.template_hu_moments[6], 7e-21, 1e-30);
        CHECK(loaded.shape.hu_method == opencia::HuDistanceMethod::kI3);
        CHECK(loaded.rank_by == opencia::RankBy::kArea);
        CHECK(loaded.max_results == 3);
        CHECK_NEAR(loaded.max_box_overlap, 0.25, 1e-12);
        CHECK_NEAR(loaded.large_area_px, 12345, 1e-9);
        CHECK(loaded.debug.log_level == opencia::LogLevel::kDebug);
        CHECK(loaded.debug.output_dir == "out dir");
    }
    // Partial file: the shape defaults come from the named type.
    const std::string partial = (temp_dir() / "partial.yaml").string();
    const std::string text =
        "# Standard YAML without OpenCV's directive.\nshape:\n  type: circle\ncolor:\n  ranges:\n"
        "    - { preset: orange, v_min: 50 }\n";
    CHECK(opencia::internal::write_file(partial,
                                        std::vector<std::uint8_t>(text.begin(), text.end())));
    DetectorParams loaded;
    CHECK(opencia::load_params(partial, loaded) == opencia::Status::kOk);
    CHECK(loaded.shape.type == Shape::kCircle);
    CHECK_NEAR(loaded.shape.max_aspect_ratio, 1.5, 1e-12);
    CHECK(loaded.color.ranges.size() == 1 && loaded.color.ranges[0].v_min == 50);
    CHECK(loaded.color.ranges[0].h_max == opencia::presets::orange().h_max);
    // A file written by OpenCV 5 ("%YAML 1.2") must load with OpenCV 4 as well.
    const std::string v5_path = (temp_dir() / "opencv5.yaml").string();
    const std::string v5_text = "%YAML 1.2\n---\nmax_results: 7\n";
    CHECK(opencia::internal::write_file(v5_path,
                                        std::vector<std::uint8_t>(v5_text.begin(), v5_text.end())));
    CHECK(opencia::load_params(v5_path, loaded) == opencia::Status::kOk);
    CHECK(loaded.max_results == 7);
    CHECK(opencia::load_params((temp_dir() / "nope.yaml").string(), loaded) ==
          opencia::Status::kFileNotFound);
}

void test_params_types() {
    const std::string path = (temp_dir() / "types.yaml").string();
    std::string error;
    const auto load = [&](const std::string& text, DetectorParams& params) {
        CHECK(opencia::internal::write_file(path,
                                            std::vector<std::uint8_t>(text.begin(), text.end())));
        return opencia::load_params(path, params, &error);
    };
    // YAML and JSON booleans as well as 0 and 1. "false" used to be read as true.
    for (const char* text :
         {"shape:\n  merge_stacked_blobs: false\n", "shape:\n  merge_stacked_blobs: False\n",
          "shape:\n  merge_stacked_blobs: 0\n", "{\"shape\": {\"merge_stacked_blobs\": false}}"}) {
        DetectorParams params;
        CHECK(load(text, params) == opencia::Status::kOk);
        CHECK(!params.shape.merge_stacked_blobs);
    }
    DetectorParams params;
    params.shape.merge_stacked_blobs = false;
    CHECK(load("shape:\n  merge_stacked_blobs: true\n", params) == opencia::Status::kOk);
    CHECK(params.shape.merge_stacked_blobs);

    // Values of the wrong type are errors that name the key, not huge numbers.
    for (const auto& [key, text] : std::vector<std::pair<std::string, std::string>>{
             {"max_results", "max_results: many\n"},
             {"max_results", "max_results: 2.7\n"},
             {"max_results", "max_results: 1e12\n"},
             {"max_results", "max_results: [ 1 ]\n"},
             {"min_area_px", "min_area_px: big\n"},
             {"rank_by", "rank_by: 5\n"},
             {"rank_by", "rank_by: [ area ]\n"},
             {"shape.type", "shape:\n  type: 5\n"},
             {"merge_stacked_blobs", "shape:\n  merge_stacked_blobs: maybe\n"},
             {"merge_stacked_blobs", "shape:\n  merge_stacked_blobs: 2\n"},
             {"merge_stacked_blobs", "shape:\n  merge_stacked_blobs: -1\n"},
             {"template_hu_moments", "shape:\n  template_hu_moments: [ 1, 2, 3, a, 5, 6, 7 ]\n"},
             {"output_dir", "debug:\n  output_dir: [ x ]\n"}}) {
        DetectorParams unchanged;
        unchanged.max_results = 42;
        CHECK(load(text, unchanged) == opencia::Status::kInvalidParams);
        CHECK(error.find(key) != std::string::npos);
        CHECK(unchanged.max_results == 42);
    }
    CHECK(load("max_results: 3.0\ndebug:\n  log_level: 4\n", params) == opencia::Status::kOk);
    CHECK(params.max_results == 3);
    CHECK(params.debug.log_level == opencia::LogLevel::kDebug);
    // Editors on Windows may put a byte order mark in front of the first key.
    CHECK(load("\xEF\xBB\xBFmax_results: 6\n", params) == opencia::Status::kOk);
    CHECK(params.max_results == 6);

    // A colon in a comment must not change the value in front of it.
    CHECK(load("# First: line\nmax_results: 5  # Note: five\ndebug:\n"
               "  log_level: debug   # info: one line\n  output_dir: \"a # \\\"b: c\"  # d: e\n",
               params) == opencia::Status::kOk);
    CHECK(params.max_results == 5);
    CHECK(params.debug.log_level == opencia::LogLevel::kDebug);
    CHECK(params.debug.output_dir == "a # \"b: c");
    CHECK(load("debug:\n  output_dir: 'x # y'\n", params) == opencia::Status::kOk);
    CHECK(params.debug.output_dir == "x # y");
    CHECK(load("debug:\n  output_dir: a#b\n", params) == opencia::Status::kOk);
    CHECK(params.debug.output_dir == "a#b");

    // Folder names that look like FileStorage syntax. "}" used to crash.
    for (const char* name : {"types.yaml", "types.json", "types.xml"}) {
        for (const char* folder : {"}", "]", "{x}", "[x]", "a: b", "plain"}) {
            const std::string file = (temp_dir() / name).string();
            DetectorParams saved;
            saved.debug.output_dir = folder;
            CHECK(opencia::save_params(file, saved) == opencia::Status::kOk);
            DetectorParams loaded;
            CHECK(opencia::load_params(file, loaded) == opencia::Status::kOk);
            CHECK(loaded.debug.output_dir == folder);
        }
    }
}

void test_geometry() {
    const cv::Size size(1280, 960);
    for (const auto projection :
         {opencia::Projection::kPinhole, opencia::Projection::kEquidistant}) {
        const opencia::CameraModel camera =
            opencia::CameraModel::from_field_of_view(size, 100.0 * CV_PI / 180.0, projection);
        CHECK(camera.is_valid());
        CHECK_NEAR(camera.horizontal_angle({1279.5, 479.5}), 50.0 * CV_PI / 180.0, 1e-9);
        CHECK_NEAR(camera.off_axis_angle(opencia::image_center(size)), 0.0, 1e-12);

        // Project the corners of a 0.85 m square lying 3.2 m below the camera.
        const double altitude = 3.2;
        const double half = 0.425;
        std::vector<cv::Point2d> pixels;
        for (const cv::Point2d corner : {cv::Point2d(-half, -half), cv::Point2d(half, -half),
                                         cv::Point2d(-half, half), cv::Point2d(half, half)}) {
            const cv::Point2d shifted = corner + cv::Point2d(0.3, -0.2);  // Off center.
            const double theta = std::atan(std::hypot(shifted.x, shifted.y) / altitude);
            const double radius_norm =
                projection == opencia::Projection::kPinhole ? std::tan(theta) : theta;
            const double phi = std::atan2(shifted.y, shifted.x);
            pixels.emplace_back(
                camera.principal_point_px.x + camera.focal_length_px * radius_norm * std::cos(phi),
                camera.principal_point_px.y + camera.focal_length_px * radius_norm * std::sin(phi));
        }
        const opencia::AltitudeEstimate estimate =
            opencia::estimate_altitude_from_markers(pixels, 2 * half, camera);
        CHECK(estimate.valid);
        CHECK_NEAR(estimate.altitude, altitude, 1e-6);
        CHECK(estimate.edge_altitudes.size() == 4);
        CHECK(estimate.order.size() == 4);
        // A misplaced fifth "marker" must not ruin the median too much.
        const opencia::AltitudeEstimate two =
            opencia::estimate_altitude_from_markers({pixels[0], pixels[1]}, 2 * half, camera);
        CHECK(two.valid && two.edge_altitudes.size() == 1);
        CHECK_NEAR(two.altitude, altitude, 1e-6);
    }
    const opencia::CameraModel pinhole =
        opencia::CameraModel::from_field_of_view(size, 60.0 * CV_PI / 180.0);
    const double range = opencia::estimate_range_from_width(100.0, 0.3, pinhole);
    CHECK_NEAR(range, 0.3 * pinhole.focal_length_px / 100.0, 1e-9);
    CHECK(opencia::estimate_range_from_width(-1.0, 0.3, pinhole) < 0.0);
    CHECK(!opencia::estimate_altitude_from_markers({{1.0, 2.0}}, 1.0, pinhole).valid);
}

void test_draw_and_debug_output() {
    cv::Mat scene = make_scene();
    cv::circle(scene, {300, 300}, 60, kRed, cv::FILLED);
    cv::rectangle(scene, cv::Rect(520, 100, 120, 120), kRed, cv::FILLED);
    DetectorParams params = params_for(Shape::kCircle);
    params.debug.log_level = opencia::LogLevel::kTrace;
    params.debug.output_dir = (temp_dir() / "debug").string();
    // The detector creates the folder itself.
    std::filesystem::remove_all(params.debug.output_dir);

    std::vector<std::string> messages;
    opencia::set_log_sink([&messages](opencia::LogLevel, const std::string& message) {
        messages.push_back(message);
    });
    opencia::Detector detector(params);
    const DetectionResult result = detector.detect(scene);
    opencia::set_log_sink(nullptr);

    CHECK(result.detections.size() == 1);
    bool summary_found = false;
    for (const std::string& message : messages) {
        summary_found = summary_found || message.find("800x600 1 circle") != std::string::npos;
    }
    CHECK(summary_found);
    const std::filesystem::path out = params.debug.output_dir;
    CHECK(std::filesystem::exists(out / "frame_0_opencia.jpg"));
    CHECK(std::filesystem::exists(out / "frame_0_mask.png"));
    int candidate_images = 0;
    for (const auto& entry : std::filesystem::directory_iterator(out)) {
        candidate_images +=
            entry.path().filename().string().find("_cand") != std::string::npos ? 1 : 0;
    }
    CHECK(candidate_images == 2);

    if (!result.detections.empty()) {
        const std::string label = opencia::format_label(result.detections.front(), 1);
        CHECK(label.rfind("#1 circle ", 0) == 0);
        CHECK(label.find("% (300, 300)") != std::string::npos);
    }
    cv::Mat half;
    cv::resize(scene, half, {}, 0.5, 0.5, cv::INTER_AREA);
    const cv::Mat annotated = opencia::annotate(half, result);
    CHECK(annotated.size() == half.size());
    CHECK(cv::norm(annotated, half, cv::NORM_L1) > 0.0);

    // Info level, no debug images without a file or output_dir.
    params.debug.log_level = opencia::LogLevel::kOff;
    std::filesystem::remove_all(out);
    opencia::detect(scene, params);
    CHECK(!std::filesystem::exists(out / "frame_0_opencia.jpg"));
}

void test_names() {
    for (int i = 0; i <= 7; ++i) {
        Shape parsed = Shape::kAny;
        const auto shape = static_cast<Shape>(i);
        CHECK(opencia::parse_shape(opencia::to_string(shape), parsed) && parsed == shape);
    }
    opencia::LogLevel level = opencia::LogLevel::kOff;
    CHECK(opencia::parse_log_level("DEBUG", level) && level == opencia::LogLevel::kDebug);
    CHECK(opencia::parse_log_level("5", level) && level == opencia::LogLevel::kTrace);
    CHECK(!opencia::parse_log_level("loud", level));
    CHECK(std::string(opencia::to_string(opencia::Status::kFileNotFound)) == "file_not_found");
}

}  // namespace

// Usage: opencia_test [name-filter]. Without a filter every test runs.
int main(int argc, char** argv) {
    const std::string filter = argc > 1 ? argv[1] : "";
    const std::vector<std::pair<const char*, std::function<void()>>> tests = {
        {"hsv_range", test_hsv_range},
        {"suggest_hsv_range", test_suggest_hsv_range},
        {"mean_brightness", test_mean_brightness},
        {"circle", test_circle},
        {"ellipse_and_ranking", test_ellipse_and_ranking},
        {"triangle", test_triangle},
        {"rectangle", test_rectangle},
        {"polygon", test_polygon},
        {"polygon_corners_and_duplicates", test_polygon_corners_and_duplicates},
        {"color_cone", test_color_cone},
        {"template", test_template},
        {"hu_distance_matches_opencv", test_hu_distance_matches_opencv},
        {"large_blob_and_any", test_large_blob_and_any},
        {"processing_scale_and_mask", test_processing_scale_and_mask},
        {"file_input_and_reduced_jpeg", test_file_input_and_reduced_jpeg},
        {"invalid_input", test_invalid_input},
        {"params_round_trip", test_params_round_trip},
        {"params_types", test_params_types},
        {"geometry", test_geometry},
        {"draw_and_debug_output", test_draw_and_debug_output},
        {"names", test_names},
    };
    std::cout << "openCIA " << opencia::kVersionString << " with OpenCV " << CV_VERSION << "\n";
    for (const auto& [name, test] : tests) {
        if (std::string(name).find(filter) == std::string::npos) {
            continue;
        }
        const int failures_before = g_failures;
        try {
            test();
        } catch (const std::exception& error) {
            ++g_failures;
            std::cerr << name << ": exception: " << error.what() << "\n";
        }
        std::cout << (g_failures == failures_before ? "[ OK ] " : "[FAIL] ") << name << "\n";
    }
    std::cout << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
