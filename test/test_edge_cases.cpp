// Error paths and boundary conditions of the core library. test_opencia.cpp covers the
// detection behavior itself.
#include <cstdint>
#include <limits>
#include <opencv2/imgproc.hpp>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "internal.hpp"
#include "opencia/opencia.hpp"

namespace {

namespace fs = std::filesystem;
using opencia::DetectionResult;
using opencia::DetectorParams;
using opencia::LogLevel;
using opencia::RejectReason;
using opencia::Shape;
using opencia::Status;

const cv::Scalar kRed(30, 20, 220);
const double kNan = std::numeric_limits<double>::quiet_NaN();
const double kInfinity = std::numeric_limits<double>::infinity();

fs::path g_dir;

DetectorParams params_for(Shape shape, int max_results = 10) {
    DetectorParams params;
    params.shape = opencia::ShapeParams::defaults_for(shape);
    params.max_results = max_results;
    params.debug.log_level = LogLevel::kOff;
    return params;
}

cv::Mat gray_scene(cv::Size size = {400, 300}) {
    return cv::Mat(size, CV_8UC3, cv::Scalar(100, 100, 100));
}

std::string write_text(const std::string& name, const std::string& text) {
    const std::string path = (g_dir / name).string();
    CHECK(opencia::internal::write_file(path, {text.begin(), text.end()}));
    return path;
}

// Collects log messages while it is alive.
class LogCapture {
   public:
    LogCapture() {
        opencia::set_log_sink([this](LogLevel level, const std::string& message) {
            text += std::string(opencia::to_string(level)) + ": " + message + "\n";
        });
    }
    ~LogCapture() {
        opencia::set_log_sink(nullptr);
    }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    bool contains(const std::string& part) const {
        return text.find(part) != std::string::npos;
    }

    std::string text;
};

// ---------------------------------------------------------------------------------------

// Every enumerator has its own name; a value outside the enumeration gives @p fallback.
template <typename Enum>
void check_names(int count, const std::string& fallback) {
    std::set<std::string> names;
    for (int i = 0; i < count; ++i) {
        names.insert(opencia::to_string(static_cast<Enum>(i)));
    }
    CHECK_EQ(names.size(), static_cast<std::size_t>(count));
    CHECK_EQ(names.count("unknown"), 0U);
    CHECK_EQ(std::string(opencia::to_string(static_cast<Enum>(200))), fallback);
}

void test_names() {
    check_names<Status>(10, "unknown");
    check_names<LogLevel>(6, "unknown");
    check_names<Shape>(8, "unknown");
    check_names<RejectReason>(10, "unknown");
    check_names<opencia::DetectionKind>(2, "shape");
    Shape shape = Shape::kCircle;
    CHECK(!opencia::parse_shape("blob", shape));
    CHECK_EQ(shape, Shape::kCircle);
}

void test_default_log_sink() {
    std::streambuf* const original = std::cerr.rdbuf();
    std::ostringstream captured;
    std::cerr.rdbuf(captured.rdbuf());
    opencia::log(LogLevel::kWarn, LogLevel::kError, "shown");
    opencia::log(LogLevel::kWarn, LogLevel::kInfo, "hidden");
    opencia::log(LogLevel::kTrace, LogLevel::kOff, "hidden");
    std::cerr.rdbuf(original);
    CHECK_EQ(captured.str(), "[opencia] ERROR: shown\n");
}

void test_validation_messages() {
    struct Case {
        const char* message;  // Part of the expected message.
        std::function<void(DetectorParams&)> change;
    };
    const std::vector<Case> cases = {
        {"processing_scale", [](DetectorParams& p) { p.processing_scale = 1.1; }},
        {"processing_scale", [](DetectorParams& p) { p.processing_scale = kNan; }},
        {"min_area_px", [](DetectorParams& p) { p.min_area_px = -1.0; }},
        {"large_area_px", [](DetectorParams& p) { p.large_area_px = kInfinity; }},
        {"max_box_overlap", [](DetectorParams& p) { p.max_box_overlap = 1.5; }},
        {"max_box_overlap", [](DetectorParams& p) { p.max_box_overlap = -0.5; }},
        {"max_candidates", [](DetectorParams& p) { p.max_candidates = 0; }},
        {"max_results", [](DetectorParams& p) { p.max_results = 0; }},
        {"at least one range", [](DetectorParams& p) { p.color.ranges.clear(); }},
        {"color.ranges[1]", [](DetectorParams& p) { p.color.ranges.push_back({0, 180}); }},
        {"color.ranges[0]", [](DetectorParams& p) { p.color.ranges = {{-1, 10}}; }},
        {"color.ranges[0]", [](DetectorParams& p) { p.color.ranges = {{0, 10, 0, 256}}; }},
        {"color.ranges[0]", [](DetectorParams& p) { p.color.ranges = {{0, 9, 0, 9, 9, 0}}; }},
        {"kernel", [](DetectorParams& p) { p.color.open_kernel_px = -1; }},
        {"kernel", [](DetectorParams& p) { p.color.close_kernel_px = -1; }},
        {"min_score", [](DetectorParams& p) { p.shape.min_score = -0.1; }},
        {"aspect", [](DetectorParams& p) { p.shape.min_aspect_ratio = 0.5; }},
        {"aspect", [](DetectorParams& p) { p.shape.max_aspect_ratio = 0.5; }},
        {"angle", [](DetectorParams& p) { p.shape.min_angle_deg = -1.0; }},
        {"angle", [](DetectorParams& p) { p.shape.min_angle_deg = 175.0; }},
        {"angle", [](DetectorParams& p) { p.shape.max_angle_deg = 181.0; }},
        {"max_tilt_deg", [](DetectorParams& p) { p.shape.max_tilt_deg = 91.0; }},
        {"max_tilt_deg", [](DetectorParams& p) { p.shape.max_tilt_deg = -1.0; }},
        {"max_stack_gap", [](DetectorParams& p) { p.shape.max_stack_gap = -1.0; }},
        {"polygon_vertices",
         [](DetectorParams& p) {
             p.shape.type = Shape::kPolygon;
             p.shape.polygon_vertices = 2;
         }},
        {"needs 7 values", [](DetectorParams& p) { p.shape.type = Shape::kTemplate; }},
        {"must be finite",
         [](DetectorParams& p) {
             p.shape.type = Shape::kTemplate;
             p.shape.template_hu_moments = {1, 2, 3, kNan, 5, 6, 7};
         }},
    };
    CHECK(DetectorParams().validate().empty());
    for (const Case& item : cases) {
        DetectorParams params;
        item.change(params);
        const std::string message = params.validate();
        check::report(message.find(item.message) != std::string::npos, __FILE__, __LINE__,
                      std::string("expected '") + item.message + "' in '" + message + "'");
    }
}

void test_detector_input_errors() {
    opencia::Detector detector;  // Default parameters.
    CHECK_EQ(detector.params().shape.type, Shape::kEllipse);
    DetectorParams params = params_for(Shape::kCircle);
    detector.set_params(params);
    CHECK_EQ(detector.detect(cv::Mat(9, 9, CV_8UC1, cv::Scalar(0))).status,
             Status::kUnsupportedImage);
    // Volumes are not images. OpenCV refuses them, and the detector turns that into a status.
    const std::vector<int> volume = {4, 5, 6};
    params.processing_scale = 0.5;
    detector.set_params(params);
    DetectionResult result = detector.detect(cv::Mat(volume, CV_8UC3, cv::Scalar::all(0)));
    CHECK_EQ(result.status, Status::kOpenCvError);
    CHECK(!result.message.empty());

    CHECK_EQ(detector.detect_mask(cv::Mat()).status, Status::kEmptyImage);
    CHECK_EQ(detector.detect_mask(gray_scene()).status, Status::kUnsupportedImage);
    CHECK_EQ(detector.detect_mask(cv::Mat(volume, CV_8UC1, cv::Scalar::all(1))).status,
             Status::kOpenCvError);

    CHECK(!opencia::detect_file(write_text("empty.jpg", ""), params).ok());
    params.max_results = 0;
    detector.set_params(params);
    result = detector.detect_mask(cv::Mat(9, 9, CV_8UC1, cv::Scalar(1)));
    CHECK_EQ(result.status, Status::kInvalidParams);
    CHECK_EQ(detector.detect_file("unused.jpg").status, Status::kInvalidParams);
}

void test_bgra_and_candidate_limit() {
    cv::Mat scene = gray_scene();
    cv::circle(scene, {80, 100}, 40, kRed, cv::FILLED);
    cv::circle(scene, {200, 100}, 30, kRed, cv::FILLED);
    cv::circle(scene, {320, 100}, 20, kRed, cv::FILLED);
    cv::Mat bgra;
    cv::cvtColor(scene, bgra, cv::COLOR_BGR2BGRA);
    DetectorParams params = params_for(Shape::kCircle);
    params.max_candidates = 2;
    const DetectionResult result = opencia::detect(bgra, params);
    CHECK_EQ(result.detections.size(), 2U);  // The two largest.
    CHECK_EQ(result.skipped_count, 1);
    CHECK_EQ(result.component_count, 3);
    for (const opencia::Detection& detection : result.detections) {
        CHECK(detection.centroid_px.x < 250);
    }
}

void test_ranking_ties() {
    cv::Mat scene = gray_scene();
    cv::rectangle(scene, cv::Rect(20, 20, 40, 40), kRed, cv::FILLED);
    cv::rectangle(scene, cv::Rect(120, 20, 60, 60), kRed, cv::FILLED);
    cv::rectangle(scene, cv::Rect(220, 20, 60, 60), kRed, cv::FILLED);
    DetectorParams params = params_for(Shape::kAny);
    // Every kAny score is 1, so the larger area comes first.
    DetectionResult result = opencia::detect(scene, params);
    CHECK_EQ(result.detections.size(), 3U);
    CHECK_NEAR(result.detections.back().area_px, 1600.0, 1e-9);
    // Equal areas and scores keep the scan order.
    params.rank_by = opencia::RankBy::kArea;
    result = opencia::detect(scene, params);
    CHECK_EQ(result.detections.size(), 3U);
    CHECK_NEAR(result.detections[0].bounding_box_px.x, 120.0, 1e-9);
    CHECK_NEAR(result.detections[1].bounding_box_px.x, 220.0, 1e-9);
}

void test_files_and_scales() {
    cv::Mat scene = gray_scene({1000, 700});
    cv::circle(scene, {400, 300}, 120, kRed, cv::FILLED);
    const std::string jpg = (g_dir / "scene.jpg").string();
    const std::string png = (g_dir / "scene.png").string();
    CHECK_EQ(opencia::save_image(jpg, scene), Status::kOk);
    CHECK_EQ(opencia::save_image(png, scene), Status::kOk);
    // Coordinates are always those of the original image: 0.3 resizes after a 1/2 decode,
    // and PNG files are never decoded at a reduced size.
    for (const std::string& path : {jpg, png}) {
        for (const double scale : {1.0, 0.7, 0.5, 0.3, 0.125}) {
            DetectorParams params = params_for(Shape::kCircle);
            params.processing_scale = scale;
            const DetectionResult result = opencia::detect_file(path, params);
            CHECK_EQ(result.image_size, scene.size());
            CHECK_EQ(result.detections.size(), 1U);
            if (!result.detections.empty()) {
                CHECK_NEAR(result.detections[0].centroid_px.x, 400.0, 2.0);
                CHECK_NEAR(result.detections[0].centroid_px.y, 300.0, 2.0);
            }
        }
        for (const int reduction : {1, 2, 4, 8}) {
            opencia::LoadedImage loaded;
            CHECK_EQ(opencia::load_image(path, loaded, reduction), Status::kOk);
            CHECK_EQ(loaded.original_size, scene.size());
            CHECK_EQ(loaded.image.cols, (scene.cols + reduction - 1) / reduction);
            CHECK_EQ(loaded.image.rows, (scene.rows + reduction - 1) / reduction);
        }
    }
    opencia::LoadedImage loaded;
    CHECK_EQ(opencia::load_image(jpg, loaded, 3), Status::kInvalidParams);
    CHECK_EQ(opencia::load_image((g_dir / "none.jpg").string(), loaded), Status::kFileNotFound);
    CHECK_EQ(opencia::load_image(write_text("text.jpg", "text"), loaded), Status::kDecodeFailed);
    CHECK_EQ(opencia::load_image(write_text("empty.png", ""), loaded), Status::kDecodeFailed);
}

void test_save_image() {
    const cv::Mat scene = gray_scene();
    CHECK_EQ(opencia::save_image((g_dir / "x.png").string(), cv::Mat()), Status::kEmptyImage);
    CHECK_EQ(opencia::save_image((g_dir / "x.unknown").string(), scene), Status::kWriteFailed);
    CHECK_EQ(opencia::save_image((g_dir / "no" / "x.png").string(), scene), Status::kWriteFailed);
    // Without an extension the file is a PNG.
    const std::string bare = (g_dir / "bare").string();
    CHECK_EQ(opencia::save_image(bare, scene), Status::kOk);
    std::vector<std::uint8_t> bytes;
    CHECK(opencia::internal::read_file(bare, bytes));
    CHECK(bytes.size() > 4 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G');
}

void test_jpeg_headers() {
    using opencia::internal::jpeg_frame_size;
    using opencia::internal::jpeg_original_size;
    using Bytes = std::vector<std::uint8_t>;
    const cv::Size none;
    // SOF0 with height 0x0102 and width 0x0304.
    const Bytes sof = {0xFF, 0xC0, 0, 11, 8, 1, 2, 3, 4};
    const auto jpeg = [](const Bytes& before, const Bytes& after) {
        Bytes bytes = {0xFF, 0xD8};
        bytes.insert(bytes.end(), before.begin(), before.end());
        bytes.insert(bytes.end(), after.begin(), after.end());
        return bytes;
    };
    const cv::Size size(0x0304, 0x0102);
    CHECK_EQ(jpeg_frame_size(jpeg({}, sof)), size);
    CHECK_EQ(jpeg_frame_size(jpeg({0xFF}, sof)), size);                    // Fill byte.
    CHECK_EQ(jpeg_frame_size(jpeg({0xFF, 0xD0, 0xFF, 0x01}, sof)), size);  // No length.
    CHECK_EQ(jpeg_frame_size(jpeg({0xFF, 0xD8}, sof)), size);              // Repeated SOI.
    CHECK_EQ(jpeg_frame_size(jpeg({0xFF, 0xE0, 0, 4, 7, 7}, sof)), size);  // APP0.
    for (const std::uint8_t marker : {0xC4, 0xC8, 0xCC}) {                 // Not frames.
        CHECK_EQ(jpeg_frame_size(jpeg({0xFF, marker, 0, 3, 7}, sof)), size);
    }
    CHECK_EQ(jpeg_frame_size(jpeg({0x00}, sof)), none);                    // Not a marker.
    CHECK_EQ(jpeg_frame_size(jpeg({0xFF, 0xDA, 0, 2}, sof)), none);        // Scan first.
    CHECK_EQ(jpeg_frame_size(jpeg({0xFF, 0xD9, 0, 2}, sof)), none);        // End first.
    CHECK_EQ(jpeg_frame_size(jpeg({}, {0xFF, 0xC0, 0, 11, 8, 1})), none);  // Truncated.
    CHECK_EQ(jpeg_frame_size(jpeg({}, {})), none);
    CHECK(!opencia::internal::is_jpeg({0xFF, 0xD8}));
    CHECK(!opencia::internal::is_jpeg({0xFF, 0xD8, 0, 0}));

    // 772 x 258: decoded at 1/2, then rotated by EXIF, then without a usable header.
    CHECK_EQ(jpeg_original_size(jpeg({}, sof), {386, 129}, 2), size);
    CHECK_EQ(jpeg_original_size(jpeg({}, sof), {129, 386}, 2), cv::Size(258, 772));
    CHECK_EQ(jpeg_original_size(jpeg({}, {}), {10, 20}, 4), cv::Size(40, 80));
}

void test_paths() {
    std::string directory;
    std::string stem;
    opencia::internal::split_path("photo.jpg", directory, stem);
    CHECK_EQ(directory, ".");
    CHECK_EQ(stem, "photo");
    CHECK(opencia::internal::make_directories(""));
    CHECK_EQ(opencia::internal::join_path("", "x.png"), "x.png");
    const std::string file = write_text("plain_file", "x");
    CHECK(!opencia::internal::make_directories(file + "/child"));
}

void test_params_errors() {
    struct Case {
        const char* text;
        Status status;
        const char* message;
    };
    const std::vector<Case> cases = {
        {"rank_by: size\n", Status::kInvalidParams, "unknown rank_by 'size'"},
        {"shape:\n  type: blob\n", Status::kInvalidParams, "unknown shape.type 'blob'"},
        {"shape:\n  hu_method: i4\n", Status::kInvalidParams, "unknown shape.hu_method 'i4'"},
        {"debug:\n  log_level: loud\n", Status::kInvalidParams, "unknown debug.log_level 'loud'"},
        {"color:\n  ranges:\n    - { preset: pink }\n", Status::kInvalidParams,
         "unknown color preset 'pink'"},
        {"max_results: 0\n", Status::kInvalidParams, "max_results"},
        {"just text\n", Status::kDecodeFailed, ""},
        {"{ \"max_results\": \n", Status::kDecodeFailed, ""},
        {"", Status::kDecodeFailed, ""},
    };
    for (const Case& item : cases) {
        DetectorParams params;
        params.max_results = 42;
        std::string error;
        const Status status =
            opencia::load_params(write_text("bad.yaml", item.text), params, &error);
        check::report(status == item.status && !error.empty() &&
                          error.find(item.message) != std::string::npos,
                      __FILE__, __LINE__, std::string(item.text) + " gave '" + error + "'");
        CHECK_EQ(params.max_results, 42);  // A failed load changes nothing.
    }
    CHECK_EQ(opencia::save_params((g_dir / "no" / "x.yaml").string(), {}), Status::kWriteFailed);
    // OpenCV 4 cannot store a string this long. Never report success for a damaged file.
    DetectorParams oversized;
    oversized.debug.output_dir = std::string(100000, 'x');
    const std::string path = (g_dir / "x.yaml").string();
    if (opencia::save_params(path, oversized) == Status::kOk) {
        DetectorParams loaded;
        CHECK_EQ(opencia::load_params(path, loaded), Status::kOk);
        CHECK_EQ(loaded.debug.output_dir, oversized.debug.output_dir);
    }
}

void test_params_values() {
    for (const auto method : {opencia::HuDistanceMethod::kI1, opencia::HuDistanceMethod::kI2,
                              opencia::HuDistanceMethod::kI3}) {
        DetectorParams params;
        params.shape.hu_method = method;
        params.rank_by = opencia::RankBy::kArea;
        const std::string path = (g_dir / "plain").string();  // YAML without an extension.
        CHECK_EQ(opencia::save_params(path, params), Status::kOk);
        DetectorParams loaded;
        CHECK_EQ(opencia::load_params(path, loaded), Status::kOk);
        CHECK_EQ(loaded.shape.hu_method, method);
        CHECK_EQ(loaded.rank_by, opencia::RankBy::kArea);
        CHECK_EQ(opencia::load_params(write_text("s.yaml", "rank_by: Score\n"), loaded),
                 Status::kOk);
        CHECK_EQ(loaded.rank_by, opencia::RankBy::kScore);
    }
}

void test_color_and_brightness() {
    using opencia::presets::find;
    for (const char* name : {"red", "orange", "yellow", "green", "blue", "white"}) {
        opencia::HsvRange range{0, 0, 0, 0, 0, 0};
        CHECK(find(name, range));
        CHECK(range.is_valid() && range.v_max == 255);
    }
    const cv::Mat hsv(3, 4, CV_8UC3, cv::Scalar(10, 200, 200));
    cv::Mat mask;
    opencia::make_color_mask(hsv, {}, mask);
    CHECK_EQ(mask.size(), hsv.size());
    CHECK_EQ(cv::countNonZero(mask), 0);

    CHECK_NEAR(opencia::mean_brightness(cv::Mat(5, 7, CV_8UC1, cv::Scalar(42))), 42.0, 1e-9);
    CHECK(opencia::mean_brightness(cv::Mat(5, 7, CV_8UC2, cv::Scalar::all(1))) < 0.0);
    CHECK(opencia::mean_brightness(cv::Mat(5, 7, CV_16UC1, cv::Scalar(1))) < 0.0);

    // Opening removes the speck, closing bridges the gap.
    cv::Mat blobs(40, 80, CV_8UC1, cv::Scalar(0));
    blobs(cv::Rect(5, 5, 20, 20)).setTo(255);
    blobs(cv::Rect(28, 5, 20, 20)).setTo(255);
    blobs(cv::Rect(70, 30, 2, 2)).setTo(255);
    opencia::ColorFilter filter;
    filter.open_kernel_px = 5;
    filter.close_kernel_px = 5;
    opencia::apply_morphology(blobs, filter);
    CHECK_EQ(blobs.at<uchar>(31, 71), 0);
    CHECK_EQ(blobs.at<uchar>(10, 26), 255);
}

void test_geometry_limits() {
    const cv::Size size(640, 480);
    const opencia::CameraModel pinhole =
        opencia::CameraModel::from_field_of_view(size, opencia::kPi / 2.0);
    CHECK_NEAR(pinhole.vertical_angle({319.5, 239.5 - 320.0}), opencia::kPi / 4.0, 1e-9);
    CHECK_NEAR(pinhole.vertical_angle({319.5, 239.5 + 320.0}), -opencia::kPi / 4.0, 1e-9);

    opencia::CameraModel fisheye = opencia::CameraModel::from_field_of_view(
        size, opencia::kPi, opencia::Projection::kEquidistant);
    // 100 px subtend an angle of 100 / f.
    CHECK_NEAR(opencia::estimate_range_from_width(100.0, 2.0, fisheye),
               1.0 / std::tan(50.0 / fisheye.focal_length_px), 1e-9);
    CHECK(opencia::estimate_range_from_width(4.0 * 640, 2.0, fisheye) < 0.0);  // 720 degrees.
    CHECK(opencia::estimate_range_from_width(10.0, 0.0, fisheye) < 0.0);

    const std::vector<cv::Point2d> markers = {{100, 100}, {200, 100}, {200, 200}};
    CHECK(opencia::estimate_altitude_from_markers(markers, 1.0, fisheye).valid);
    CHECK(!opencia::estimate_altitude_from_markers(markers, 0.0, fisheye).valid);
    CHECK(!opencia::estimate_altitude_from_markers(markers, kInfinity, fisheye).valid);
    CHECK(!opencia::estimate_altitude_from_markers(markers, 1.0, {}).valid);
    CHECK(opencia::estimate_range_from_width(1.0, 1.0, {}) < 0.0);
    // Two markers on one spot have no edge; pixels beyond 90 degrees never hit the ground.
    CHECK(!opencia::estimate_altitude_from_markers({{9, 9}, {9, 9}}, 1.0, fisheye).valid);
    CHECK(!opencia::estimate_altitude_from_markers({{5000, 9}, {-5000, 9}}, 1.0, fisheye).valid);
}

opencia::Detection sample_detection(cv::Rect2d box) {
    opencia::Detection detection;
    detection.shape = Shape::kTriangle;
    detection.score = 0.5;
    detection.bounding_box_px = box;
    detection.centroid_px = {box.x + box.width / 2, box.y + box.height / 2};
    return detection;
}

void test_draw_options() {
    CHECK_EQ(opencia::format_label(sample_detection({0, 0, 10, 20}), 0), "triangle 50.0% (5, 10)");
    opencia::Detection large = sample_detection({0, 0, 10, 20});
    large.kind = opencia::DetectionKind::kLargeBlob;
    CHECK_EQ(opencia::format_label(large, 2), "#2 large blob (5, 10)");
    opencia::Detection blob = sample_detection({0, 0, 10, 20});
    blob.shape = Shape::kAny;
    blob.reject_reason = RejectReason::kDuplicate;
    CHECK_EQ(opencia::format_label(blob, 0), "blob 50.0% (5, 10) [duplicate]");

    DetectionResult result;
    result.image_size = {400, 300};
    result.detections = {sample_detection({150, 100, 60, 60})};
    result.detections[0].model.type = opencia::ShapeModel::Type::kPolygon;
    result.detections[0].model.polygon = {{150, 159}, {209, 159}, {180, 100}};
    result.detections[0].contour_px = {{150, 159}, {209, 159}, {180, 100}};
    const cv::Mat canvas(300, 400, CV_8UC3, cv::Scalar::all(0));

    opencia::DrawOptions nothing;
    nothing.draw_box = nothing.draw_label = nothing.draw_centroid = nothing.draw_model = false;
    const auto painted = [&](const opencia::DrawOptions& options) {
        return cv::norm(opencia::annotate(canvas, result, options), canvas, cv::NORM_L1) > 0.0;
    };
    CHECK(!painted(nothing));
    using Flag = bool opencia::DrawOptions::*;
    for (const Flag flag : {&opencia::DrawOptions::draw_box, &opencia::DrawOptions::draw_label,
                            &opencia::DrawOptions::draw_centroid, &opencia::DrawOptions::draw_model,
                            &opencia::DrawOptions::draw_contour}) {
        opencia::DrawOptions one = nothing;
        one.*flag = true;
        one.thickness = 2;
        one.font_scale = 0.5;
        CHECK(painted(one));
    }

    // Gray and BGRA inputs become BGR; without an image size nothing is drawn.
    CHECK_EQ(opencia::annotate(cv::Mat(300, 400, CV_8UC1, cv::Scalar(0)), result).type(), CV_8UC3);
    CHECK_EQ(opencia::annotate(cv::Mat(300, 400, CV_8UC4, cv::Scalar(0)), result).type(), CV_8UC3);
    cv::Mat gray(300, 400, CV_8UC1, cv::Scalar(0));
    opencia::draw_detections(gray, result);
    CHECK_EQ(gray.type(), CV_8UC3);
    cv::Mat empty;
    opencia::draw_detections(empty, result);
    CHECK(empty.empty());
    result.image_size = {};
    CHECK(!painted({}));
}

void test_crowded_labels() {
    // More labels than free places: rejected ones are dropped, accepted ones are kept.
    DetectionResult result;
    result.image_size = {200, 60};
    const cv::Mat canvas(60, 200, CV_8UC3, cv::Scalar::all(0));
    opencia::DrawOptions options;
    options.draw_box = options.draw_centroid = options.draw_model = false;
    options.draw_rejected = true;
    result.detections.assign(8, sample_detection({10, 20, 30, 20}));
    const cv::Mat accepted_only = opencia::annotate(canvas, result, options);
    result.rejected.assign(3, sample_detection({10, 20, 30, 20}));
    for (opencia::Detection& rejected : result.rejected) {
        rejected.reject_reason = RejectReason::kLowScore;
    }
    const cv::Mat with_rejected = opencia::annotate(canvas, result, options);
    CHECK(cv::norm(accepted_only, canvas, cv::NORM_L1) > 0.0);
    CHECK_NEAR(cv::norm(accepted_only, with_rejected, cv::NORM_L1), 0.0, 0.0);
    // One accepted label leaves room for a rejected one.
    result.detections.resize(1);
    const cv::Mat roomy = opencia::annotate(canvas, result, options);
    CHECK(cv::norm(roomy, accepted_only, cv::NORM_L1) > 0.0);
}

void test_debug_output() {
    cv::Mat scene = gray_scene();
    cv::rectangle(scene, cv::Rect(60, 60, 80, 60), kRed, cv::FILLED);
    cv::circle(scene, {280, 150}, 40, kRed, cv::FILLED);
    DetectorParams params = params_for(Shape::kRectangle);
    params.debug.log_level = LogLevel::kTrace;

    // In memory without a folder: messages only.
    {
        const LogCapture log;
        CHECK(opencia::detect(scene, params).ok());
        CHECK(log.contains("debug images are not saved"));
        CHECK(log.contains("solidity="));
    }
    // Polygon models are drawn on the candidate images.
    const fs::path out = g_dir / "debug";
    params.debug.output_dir = out.string();
    {
        const LogCapture log;
        CHECK(opencia::detect(scene, params).ok());
        CHECK(log.contains("saved"));
        int candidates = 0;
        for (const auto& entry : fs::directory_iterator(out)) {
            candidates += entry.path().string().find("_cand") != std::string::npos ? 1 : 0;
        }
        CHECK_EQ(candidates, 2);
    }
    // The mask entry point writes the same files.
    cv::Mat mask(300, 400, CV_8UC1, cv::Scalar(0));
    cv::rectangle(mask, cv::Rect(60, 60, 80, 60), cv::Scalar(255), cv::FILLED);
    {
        const LogCapture log;
        opencia::Detector detector(params);
        CHECK_EQ(detector.detect_mask(mask).detections.size(), 1U);
        CHECK(fs::exists(out / "mask_0_opencia.jpg"));
        CHECK(fs::exists(out / "mask_0_mask.png"));
    }
    // Directories that occupy the file names make every write fail; detection still works.
    fs::remove_all(out);
    for (const char* name : {"frame_0_opencia.jpg", "frame_0_mask.png", "frame_0_cand1_none.png"}) {
        fs::create_directories(out / name);
    }
    {
        const LogCapture log;
        CHECK_EQ(opencia::detect(scene, params).detections.size(), 1U);
        CHECK(log.contains("warn: cannot write frame_0_cand1_none.png"));
        CHECK(log.contains("frame_0_opencia.jpg"));
        CHECK(log.contains("frame_0_mask.png"));
    }
    // So does a folder that cannot be created.
    params.debug.output_dir = write_text("occupied", "x");
    {
        const LogCapture log;
        CHECK_EQ(opencia::detect(scene, params).detections.size(), 1U);
        CHECK(log.contains("warn: cannot create debug folder"));
    }
    // Large blobs and empty results have their own summary text.
    params = params_for(Shape::kTriangle);
    params.debug.log_level = LogLevel::kInfo;
    params.large_area_px = 100;
    {
        const LogCapture log;
        CHECK_EQ(opencia::detect(scene, params).detections.size(), 2U);
        CHECK(log.contains("2 large blob"));
        opencia::detect(gray_scene(), params);
        CHECK(log.contains("no detections"));
        CHECK_EQ(opencia::detect(cv::Mat(), params).status, Status::kEmptyImage);
        CHECK(log.contains("error: frame 0: empty_image"));
    }
}

// Run the shape test on a hand-made contour.
opencia::internal::ShapeFit fit(const std::vector<cv::Point>& contour, Shape shape,
                                const std::vector<cv::Point>& hull, int vertices = 6) {
    cv::Mat region(102, 102, CV_8UC1, cv::Scalar(0));
    if (!contour.empty()) {
        cv::fillPoly(region, std::vector<std::vector<cv::Point>>{contour}, cv::Scalar(255),
                     cv::LINE_8, 0, {1, 1});
    }
    opencia::internal::BlobView blob;
    blob.contour = &contour;
    blob.hull = &hull;
    blob.region = &region;
    blob.region_origin = {-1, -1};
    blob.area = cv::countNonZero(region);
    blob.image_size = {100, 100};
    opencia::ShapeParams params = opencia::ShapeParams::defaults_for(shape);
    params.polygon_vertices = vertices;
    cv::Mat canvas;
    return opencia::internal::fit_shape(blob, params, canvas);
}

void test_degenerate_shapes() {
    const std::vector<cv::Point> square = {{10, 10}, {90, 10}, {90, 90}, {10, 90}};
    const std::vector<cv::Point> line = {{10, 50}, {20, 50}, {30, 50}, {40, 50}, {50, 50}};
    const std::vector<cv::Point> dot(6, cv::Point(50, 50));
    CHECK_EQ(fit(square, Shape::kCircle, square).reason, RejectReason::kTooFewPoints);
    CHECK_EQ(fit(line, Shape::kRectangle, line).reason, RejectReason::kFitFailed);
    CHECK_EQ(fit(dot, Shape::kPolygon, {dot[0]}, 3).reason, RejectReason::kVertexCount);
    CHECK_NEAR(opencia::internal::aspect_ratio_of({}), 1.0, 0.0);
    CHECK_NEAR(opencia::internal::aspect_ratio_of(line), 41.0, 1e-3);

    // Specks from 1 to 5 pixels wide: every shape gives a verdict, never an error.
    cv::Mat specks = gray_scene();
    for (int i = 1; i <= 5; ++i) {
        cv::rectangle(specks, cv::Rect(40 * i, 40, i, 1), kRed, cv::FILLED);
        cv::rectangle(specks, cv::Rect(40 * i, 90, 1, i), kRed, cv::FILLED);
        cv::rectangle(specks, cv::Rect(40 * i, 140, i, i), kRed, cv::FILLED);
        cv::line(specks, {40 * i, 190}, {40 * i + i, 190 + i}, kRed);
    }
    for (int type = 1; type <= 6; ++type) {
        DetectorParams params = params_for(static_cast<Shape>(type));
        params.min_area_px = 0;
        params.max_candidates = 1000;
        params.shape.merge_stacked_blobs = false;
        params.shape.polygon_vertices = 3;
        const DetectionResult result = opencia::detect(specks, params);
        CHECK(result.ok());
        CHECK_EQ(result.detections.size() + result.rejected.size(),
                 static_cast<std::size_t>(result.component_count));
        for (const opencia::Detection& rejected : result.rejected) {
            CHECK(rejected.score >= 0.0 && rejected.score <= 1.0);
        }
    }

    CHECK_EQ(opencia::compute_hu_moments(cv::Mat()), opencia::HuMoments{});
    opencia::HuMoments some{};
    some[0] = 0.2;
    CHECK(opencia::hu_distance(some, {}, opencia::HuDistanceMethod::kI1) > 1e300);
    CHECK_NEAR(opencia::hu_similarity(-1.0), 1.0, 1e-12);
}

void test_tilted_cone() {
    // The same triangle upright and turned by 40 degrees (its base is no longer level).
    for (const double degrees : {0.0, 40.0}) {
        const double angle = degrees * opencia::kPi / 180.0;
        std::vector<cv::Point> corners;
        for (const cv::Point2d& p :
             {cv::Point2d(-45, 60), cv::Point2d(45, 60), cv::Point2d(0, -80)}) {
            corners.emplace_back(cvRound(200 + p.x * std::cos(angle) - p.y * std::sin(angle)),
                                 cvRound(150 + p.x * std::sin(angle) + p.y * std::cos(angle)));
        }
        cv::Mat scene = gray_scene();
        cv::fillPoly(scene, std::vector<std::vector<cv::Point>>{corners}, kRed);
        const DetectionResult result = opencia::detect(scene, params_for(Shape::kColorCone));
        if (degrees == 0.0) {
            CHECK_EQ(result.detections.size(), 1U);
        } else {
            CHECK_EQ(result.rejected.size(), 1U);
            CHECK(!result.rejected.empty() &&
                  result.rejected[0].reject_reason == RejectReason::kOrientation);
        }
    }
}

}  // namespace

int main() {
    g_dir = check::fresh_dir("opencia_edge_test");
    return check::run({
        {"names", test_names},
        {"default_log_sink", test_default_log_sink},
        {"validation_messages", test_validation_messages},
        {"detector_input_errors", test_detector_input_errors},
        {"bgra_and_candidate_limit", test_bgra_and_candidate_limit},
        {"ranking_ties", test_ranking_ties},
        {"files_and_scales", test_files_and_scales},
        {"save_image", test_save_image},
        {"jpeg_headers", test_jpeg_headers},
        {"paths", test_paths},
        {"params_errors", test_params_errors},
        {"params_values", test_params_values},
        {"color_and_brightness", test_color_and_brightness},
        {"geometry_limits", test_geometry_limits},
        {"draw_options", test_draw_options},
        {"crowded_labels", test_crowded_labels},
        {"debug_output", test_debug_output},
        {"degenerate_shapes", test_degenerate_shapes},
        {"tilted_cone", test_tilted_cone},
    });
}
