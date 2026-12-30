#include "opencia/detector.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <opencv2/imgcodecs.hpp>
#include <sstream>
#include <utility>

#include "internal.hpp"
#include "opencia/draw.hpp"
#include "opencia/geometry.hpp"
#include "opencia/io.hpp"
#include "opencv_compat.hpp"

namespace opencia {

// Mapping between processing-resolution pixels and original-image pixels. Pixel centers
// sit at integer coordinates, so a processed pixel x covers original pixels around
// (x + 0.5) / sx - 0.5 (this matches cv::resize with INTER_AREA and JPEG DCT scaling).
struct Detector::ScaleMap {
    double sx = 1.0;  // Processed pixels per original pixel, horizontally.
    double sy = 1.0;  // Processed pixels per original pixel, vertically.
    cv::Size original_size;
    cv::Size processed_size;

    double scale() const {
        return std::sqrt(sx * sy);
    }
    cv::Point2d point(const cv::Point2d& p) const {
        return {(p.x + 0.5) / sx - 0.5, (p.y + 0.5) / sy - 0.5};
    }
    cv::Point2f point(const cv::Point2f& p) const {
        const cv::Point2d mapped = point(cv::Point2d(p.x, p.y));
        return {static_cast<float>(mapped.x), static_cast<float>(mapped.y)};
    }
    double area(double processed_area) const {
        return processed_area / (sx * sy);
    }
    cv::Rect2d box(const cv::Rect& processed) const {
        // Box edges (not pixel centers) scale directly.
        return {processed.x / sx, processed.y / sy, processed.width / sx, processed.height / sy};
    }
};

namespace {

class Stopwatch {
   public:
    Stopwatch() : start_(cv::getTickCount()) {}
    double elapsed_ms() const {
        return static_cast<double>(cv::getTickCount() - start_) * 1000.0 / cv::getTickFrequency();
    }
    void restart() {
        start_ = cv::getTickCount();
    }

   private:
    std::int64_t start_;
};

std::string format(const char* pattern, double a, double b) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), pattern, a, b);
    return buffer;
}

std::string format(const char* pattern, double a) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), pattern, a);
    return buffer;
}

// Pairwise grouping is quadratic; more pieces than this are not considered for merging.
constexpr std::size_t kMaxGroupingCandidates = 64;

// Fill every column between its first and last foreground pixel. Applied to merged cone
// bands, this closes the white stripes but keeps the outline.
void fill_vertical_gaps(cv::Mat& mask) {
    for (int x = 0; x < mask.cols; ++x) {
        int first = -1;
        int last = -1;
        for (int y = 0; y < mask.rows; ++y) {
            if (mask.at<std::uint8_t>(y, x) != 0) {
                first = first < 0 ? y : first;
                last = y;
            }
        }
        for (int y = first + 1; first >= 0 && y < last; ++y) {
            mask.at<std::uint8_t>(y, x) = 255;
        }
    }
}

// Intersection area divided by the area of the smaller box (1 = one box inside the other).
double box_overlap(const cv::Rect2d& a, const cv::Rect2d& b) {
    const double smaller = std::min(a.area(), b.area());
    return smaller > 0.0 ? (a & b).area() / smaller : 0.0;
}

bool finite_non_negative(double value) {
    return std::isfinite(value) && value >= 0.0;
}

std::string validate_shape(const ShapeParams& shape) {
    if (!(shape.min_score >= 0.0 && shape.min_score <= 1.0)) {
        return "shape.min_score must be in [0, 1]";
    }
    if (!(shape.min_aspect_ratio >= 1.0) || !(shape.max_aspect_ratio >= shape.min_aspect_ratio)) {
        return "shape aspect ratios must satisfy 1 <= min_aspect_ratio <= max_aspect_ratio";
    }
    if (!(shape.min_angle_deg >= 0.0 && shape.min_angle_deg <= shape.max_angle_deg &&
          shape.max_angle_deg <= 180.0)) {
        return "shape angles must satisfy 0 <= min_angle_deg <= max_angle_deg <= 180";
    }
    if (!(shape.max_tilt_deg >= 0.0 && shape.max_tilt_deg <= 90.0)) {
        return "shape.max_tilt_deg must be in [0, 90]";
    }
    if (!finite_non_negative(shape.max_stack_gap)) {
        return "shape.max_stack_gap must be finite and >= 0";
    }
    if (shape.type == Shape::kPolygon && shape.polygon_vertices < 3) {
        return "shape.polygon_vertices must be at least 3";
    }
    if (shape.type == Shape::kTemplate) {
        if (shape.template_hu_moments.size() != 7) {
            return "shape.template_hu_moments needs 7 values (see `opencia_cli hu`)";
        }
        for (const double value : shape.template_hu_moments) {
            if (!std::isfinite(value)) {
                return "shape.template_hu_moments must be finite";
            }
        }
    }
    return {};
}

// Order of accepted detections: large blobs first (largest first), then shape matches by
// score or area.
bool ranks_before(const Detection& a, const Detection& b, RankBy rank_by) {
    if (a.kind != b.kind) {
        return a.kind == DetectionKind::kLargeBlob;
    }
    if (a.kind == DetectionKind::kLargeBlob || rank_by == RankBy::kArea) {
        if (a.area_px != b.area_px) {
            return a.area_px > b.area_px;
        }
        return a.score > b.score;
    }
    if (a.score != b.score) {
        return a.score > b.score;
    }
    return a.area_px > b.area_px;
}

std::string summary_line(const DetectionResult& result) {
    std::ostringstream line;
    line << result.source << ": " << result.image_size.width << 'x' << result.image_size.height;
    if (result.detections.empty()) {
        line << " no detections";
    }
    int shapes = 0;
    int large = 0;
    for (const Detection& detection : result.detections) {
        (detection.kind == DetectionKind::kLargeBlob ? large : shapes) += 1;
    }
    if (shapes > 0) {
        line << ' ' << shapes << ' ' << to_string(result.detections.back().shape);
    }
    if (large > 0) {
        line << (shapes > 0 ? ", " : " ") << large << " large blob";
    }
    line << format(", %.1f ms", result.timing.total_ms);
    return line.str();
}

std::string detail_line(const Detection& detection, int rank) {
    std::ostringstream line;
    line << "  " << format_label(detection, rank) << format(" area=%.0f", detection.area_px)
         << format(" aspect=%.2f", detection.aspect_ratio)
         << format(" offset=(%+.1f, %+.1f)", detection.offset_px.x, detection.offset_px.y)
         << " label=" << detection.label;
    return line.str();
}

std::string trace_line(const Detection& detection) {
    std::ostringstream line;
    line << "    solidity=" << detection.solidity << " circularity=" << detection.circularity
         << " hu=[";
    for (std::size_t i = 0; i < detection.hu_moments.size(); ++i) {
        line << (i == 0 ? "" : ", ") << detection.hu_moments[i];
    }
    line << ']';
    return line.str();
}

}  // namespace

const char* to_string(DetectionKind kind) {
    return kind == DetectionKind::kLargeBlob ? "large_blob" : "shape";
}

const char* to_string(RejectReason reason) {
    switch (reason) {
        case RejectReason::kNone:
            return "none";
        case RejectReason::kTooFewPoints:
            return "too_few_points";
        case RejectReason::kFitFailed:
            return "fit_failed";
        case RejectReason::kAspectRatio:
            return "aspect_ratio";
        case RejectReason::kAngle:
            return "angle";
        case RejectReason::kOrientation:
            return "orientation";
        case RejectReason::kVertexCount:
            return "vertex_count";
        case RejectReason::kLowScore:
            return "low_score";
        case RejectReason::kDuplicate:
            return "duplicate";
        case RejectReason::kRankedOut:
            return "ranked_out";
    }
    return "unknown";
}

std::string DetectorParams::validate() const {
    if (!(processing_scale > 0.0 && processing_scale <= 1.0)) {
        return "processing_scale must be in (0, 1]";
    }
    if (!finite_non_negative(min_area_px) || !finite_non_negative(large_area_px)) {
        return "min_area_px and large_area_px must be finite and >= 0";
    }
    if (!(max_box_overlap >= 0.0 && max_box_overlap <= 1.0)) {
        return "max_box_overlap must be in [0, 1]";
    }
    if (max_candidates < 1 || max_results < 1) {
        return "max_candidates and max_results must be >= 1";
    }
    if (color.ranges.empty()) {
        return "color.ranges must contain at least one range";
    }
    for (std::size_t i = 0; i < color.ranges.size(); ++i) {
        if (!color.ranges[i].is_valid()) {
            return "color.ranges[" + std::to_string(i) +
                   "] is outside H 0-179 / S,V 0-255 or has min > max for S or V";
        }
    }
    if (color.open_kernel_px < 0 || color.close_kernel_px < 0) {
        return "color kernel sizes must be >= 0";
    }
    return validate_shape(shape);
}

Detector::Detector() = default;

Detector::Detector(DetectorParams params) : params_(std::move(params)) {}

DetectionResult Detector::detect(const cv::Mat& image) {
    const Stopwatch total;
    DetectionResult result;
    result.source = "frame " + std::to_string(frame_counter_);
    const std::string stem = "frame_" + std::to_string(frame_counter_);
    ++frame_counter_;
    debug_directory_ = params_.debug.output_dir;
    cv::Mat debug_image;
    try {
        result.message = params_.validate();
        if (!result.message.empty()) {
            result.status = Status::kInvalidParams;
        } else if (image.empty()) {
            result.status = Status::kEmptyImage;
            result.message = "input image is empty";
        } else if (image.depth() != CV_8U || (image.channels() != 3 && image.channels() != 4)) {
            result.status = Status::kUnsupportedImage;
            result.message = "expected an 8-bit BGR or BGRA image";
        } else {
            const cv::Mat* bgr = &image;
            if (image.channels() == 4) {
                cv::cvtColor(image, bgra_converted_, cv::COLOR_BGRA2BGR);
                bgr = &bgra_converted_;
            }
            ScaleMap map;
            map.original_size = image.size();
            map.processed_size = image.size();
            if (params_.processing_scale < 1.0) {
                map.processed_size = {
                    std::max(1,
                             static_cast<int>(std::lround(image.cols * params_.processing_scale))),
                    std::max(1,
                             static_cast<int>(std::lround(image.rows * params_.processing_scale)))};
            }
            map.sx = static_cast<double>(map.processed_size.width) / image.cols;
            map.sy = static_cast<double>(map.processed_size.height) / image.rows;
            debug_image = process_bgr(*bgr, map, stem, result);
        }
    } catch (const cv::Exception& error) {
        result.status = Status::kOpenCvError;
        result.message = error.what();
    }
    result.timing.total_ms = total.elapsed_ms();
    report(debug_image, stem, result);
    return result;
}

DetectionResult Detector::detect_file(const std::string& path) {
    const Stopwatch total;
    DetectionResult result;
    result.source = path;
    std::string directory;
    std::string stem;
    internal::split_path(path, directory, stem);
    debug_directory_ = params_.debug.output_dir.empty() ? directory : params_.debug.output_dir;
    cv::Mat debug_image;
    try {
        result.message = params_.validate();
        std::vector<std::uint8_t> bytes;
        if (!result.message.empty()) {
            result.status = Status::kInvalidParams;
        } else if (!internal::read_file(path, bytes)) {
            result.status = Status::kFileNotFound;
            result.message = "cannot open " + path;
        } else {
            const Stopwatch decode;
            // JPEG can be decoded directly at 1/2, 1/4 or 1/8 size, which is much faster
            // than decoding everything and shrinking afterwards.
            int reduction = 1;
            if (internal::is_jpeg(bytes)) {
                for (const int candidate : {8, 4, 2}) {
                    if (params_.processing_scale * candidate <= 1.0 + 1e-9) {
                        reduction = candidate;
                        break;
                    }
                }
            }
            const int flags = reduction == 8   ? cv::IMREAD_REDUCED_COLOR_8
                              : reduction == 4 ? cv::IMREAD_REDUCED_COLOR_4
                              : reduction == 2 ? cv::IMREAD_REDUCED_COLOR_2
                                               : cv::IMREAD_COLOR;
            cv::Mat decoded;
            try {
                decoded = cv::imdecode(bytes, flags);
            } catch (const cv::Exception&) {
                // Empty and corrupt files can throw; report them like load_image() does.
                decoded.release();
            }
            result.timing.decode_ms = decode.elapsed_ms();
            if (decoded.empty()) {
                result.status = Status::kDecodeFailed;
                result.message = "cannot decode " + path;
            } else {
                ScaleMap map;
                map.original_size = decoded.size();
                if (reduction > 1) {
                    map.original_size =
                        internal::jpeg_original_size(bytes, decoded.size(), reduction);
                }
                const cv::Size target(
                    std::max(1, static_cast<int>(std::lround(map.original_size.width *
                                                             params_.processing_scale))),
                    std::max(1, static_cast<int>(std::lround(map.original_size.height *
                                                             params_.processing_scale))));
                // Within one pixel of the target, the decoded image is used as it is
                // instead of spending a full resize pass on a rounding difference.
                if (std::abs(decoded.cols - target.width) <= 1 &&
                    std::abs(decoded.rows - target.height) <= 1) {
                    map.processed_size = decoded.size();
                    map.sx = 1.0 / reduction;
                    map.sy = 1.0 / reduction;
                    if (reduction == 1) {
                        map.sx = static_cast<double>(decoded.cols) / map.original_size.width;
                        map.sy = static_cast<double>(decoded.rows) / map.original_size.height;
                    }
                } else {
                    map.processed_size = target;
                    map.sx = static_cast<double>(target.width) / map.original_size.width;
                    map.sy = static_cast<double>(target.height) / map.original_size.height;
                }
                debug_image = process_bgr(decoded, map, stem, result);
            }
        }
    } catch (const cv::Exception& error) {
        result.status = Status::kOpenCvError;
        result.message = error.what();
    }
    result.timing.total_ms = total.elapsed_ms();
    report(debug_image, stem, result);
    return result;
}

DetectionResult Detector::detect_mask(const cv::Mat& mask) {
    const Stopwatch total;
    DetectionResult result;
    result.source = "mask " + std::to_string(frame_counter_);
    const std::string stem = "mask_" + std::to_string(frame_counter_);
    ++frame_counter_;
    debug_directory_ = params_.debug.output_dir;
    cv::Mat debug_image;
    try {
        result.message = params_.validate();
        if (!result.message.empty()) {
            result.status = Status::kInvalidParams;
        } else if (mask.empty()) {
            result.status = Status::kEmptyImage;
            result.message = "input mask is empty";
        } else if (mask.type() != CV_8UC1) {
            result.status = Status::kUnsupportedImage;
            result.message = "expected an 8-bit single-channel mask";
        } else {
            ScaleMap map;
            map.original_size = mask.size();
            map.processed_size = mask.size();
            result.image_size = mask.size();
            cv::compare(mask, cv::Scalar::all(0), mask_, cv::CMP_NE);
            analyze_mask(map, stem, result);
            if (params_.debug.log_level >= LogLevel::kDebug) {
                cv::cvtColor(mask_, debug_image, cv::COLOR_GRAY2BGR);
            }
        }
    } catch (const cv::Exception& error) {
        result.status = Status::kOpenCvError;
        result.message = error.what();
    }
    result.timing.total_ms = total.elapsed_ms();
    report(debug_image, stem, result);
    return result;
}

cv::Mat Detector::process_bgr(const cv::Mat& bgr, const ScaleMap& map, const std::string& stem,
                              DetectionResult& result) {
    result.image_size = map.original_size;
    result.processing_scale = map.scale();

    const Stopwatch color;
    const cv::Mat* source = &bgr;
    if (map.processed_size != bgr.size()) {
        // Area averaging is the accurate way to shrink: every source pixel contributes.
        cv::resize(bgr, resized_, map.processed_size, 0.0, 0.0, cv::INTER_AREA);
        source = &resized_;
    }
    cv::cvtColor(*source, hsv_, cv::COLOR_BGR2HSV);
    internal::make_color_mask(hsv_, params_.color.ranges, mask_, canvas_);
    apply_morphology(mask_, params_.color, map.scale());
    result.timing.color_ms = color.elapsed_ms();

    analyze_mask(map, stem, result);
    return *source;
}

void Detector::analyze_mask(const ScaleMap& map, const std::string& stem, DetectionResult& result) {
    Stopwatch watch;
    const int count =
        cv::connectedComponentsWithStats(mask_, labels_, stats_, centroids_, 8, CV_32S);
    result.component_count = std::max(0, count - 1);
    result.timing.components_ms = watch.elapsed_ms();
    watch.restart();

    // Area thresholds are given in original pixels; convert them once.
    const double area_scale = map.sx * map.sy;
    const double min_area_processed = params_.min_area_px * area_scale;
    const double large_area_processed = params_.large_area_px * area_scale;

    std::vector<int> candidate_labels;
    for (int label = 1; label < count; ++label) {
        if (stats_.at<int>(label, cv::CC_STAT_AREA) < min_area_processed) {
            ++result.noise_count;
        } else {
            candidate_labels.push_back(label);
        }
    }
    std::stable_sort(candidate_labels.begin(), candidate_labels.end(), [this](int a, int b) {
        return stats_.at<int>(a, cv::CC_STAT_AREA) > stats_.at<int>(b, cv::CC_STAT_AREA);
    });
    std::vector<std::vector<int>> candidates;
    if (params_.shape.type == Shape::kColorCone && params_.shape.merge_stacked_blobs) {
        candidates = group_stacked_blobs(candidate_labels);
    } else {
        for (const int label : candidate_labels) {
            candidates.push_back({label});
        }
    }
    // Shape tests are the expensive part, so only the largest blobs are tested.
    const auto max_candidates = static_cast<std::size_t>(params_.max_candidates);
    if (candidates.size() > max_candidates) {
        result.skipped_count = static_cast<int>(candidates.size() - max_candidates);
        candidates.resize(max_candidates);
    }

    std::vector<Detection> accepted;
    accepted.reserve(candidates.size());
    const bool save_candidates = params_.debug.log_level >= LogLevel::kTrace;
    for (const std::vector<int>& members : candidates) {
        Detection detection = evaluate(members, map, save_candidates ? stem : std::string());
        // A close target fills the frame and is cut by the border, so its shape fails.
        // Large enough blobs are still reported, marked as large blobs.
        if (!detection.accepted() && large_area_processed > 0.0 &&
            detection.area_px * area_scale >= large_area_processed) {
            detection.kind = DetectionKind::kLargeBlob;
            detection.reject_reason = RejectReason::kNone;
        }
        (detection.accepted() ? accepted : result.rejected).push_back(std::move(detection));
    }

    const RankBy rank_by = params_.rank_by;
    std::stable_sort(
        accepted.begin(), accepted.end(),
        [rank_by](const Detection& a, const Detection& b) { return ranks_before(a, b, rank_by); });
    // Non-maximum suppression: walk in rank order and drop boxes that sit inside a kept one.
    std::vector<Detection> kept;
    kept.reserve(accepted.size());
    for (Detection& detection : accepted) {
        const bool duplicate = std::any_of(kept.begin(), kept.end(), [&](const Detection& better) {
            return box_overlap(detection.bounding_box_px, better.bounding_box_px) >
                   params_.max_box_overlap;
        });
        if (duplicate) {
            detection.reject_reason = RejectReason::kDuplicate;
            result.rejected.push_back(std::move(detection));
        } else {
            kept.push_back(std::move(detection));
        }
    }
    accepted = std::move(kept);
    const auto max_results = static_cast<std::size_t>(params_.max_results);
    for (std::size_t i = max_results; i < accepted.size(); ++i) {
        accepted[i].reject_reason = RejectReason::kRankedOut;
        result.rejected.push_back(std::move(accepted[i]));
    }
    if (accepted.size() > max_results) {
        accepted.resize(max_results);
    }
    result.detections = std::move(accepted);
    result.timing.shapes_ms = watch.elapsed_ms();
}

cv::Rect Detector::component_box(int label) const {
    return {stats_.at<int>(label, cv::CC_STAT_LEFT), stats_.at<int>(label, cv::CC_STAT_TOP),
            stats_.at<int>(label, cv::CC_STAT_WIDTH), stats_.at<int>(label, cv::CC_STAT_HEIGHT)};
}

std::vector<std::vector<int>> Detector::group_stacked_blobs(const std::vector<int>& labels) const {
    // The white reflective bands of a traffic cone cut its color into stacked pieces. Two
    // pieces belong together when they overlap horizontally by at least half of the
    // narrower one, the lower one is not much narrower (a cone widens downward), and the
    // vertical gap is at most max_stack_gap times the shorter piece. All rules are ratios,
    // so they hold at any distance, unlike a fixed closing kernel.
    const std::size_t count = std::min<std::size_t>(labels.size(), kMaxGroupingCandidates);
    std::vector<std::size_t> parent(labels.size());
    std::iota(parent.begin(), parent.end(), 0);
    const auto root = [&parent](std::size_t i) {
        while (parent[i] != i) {
            parent[i] = parent[parent[i]];
            i = parent[i];
        }
        return i;
    };
    const double max_gap = params_.shape.max_stack_gap;
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
            cv::Rect upper = component_box(labels[i]);
            cv::Rect lower = component_box(labels[j]);
            if (2 * upper.y + upper.height > 2 * lower.y + lower.height) {
                std::swap(upper, lower);
            }
            const int overlap =
                std::min(upper.x + upper.width, lower.x + lower.width) - std::max(upper.x, lower.x);
            const int shorter = std::min(upper.height, lower.height);
            const int gap = lower.y - (upper.y + upper.height);
            const bool aligned = 2 * overlap >= std::min(upper.width, lower.width);
            const bool widening = 5 * lower.width >= 4 * upper.width;
            const bool close = gap <= max_gap * shorter && 4 * gap >= -shorter;
            if (aligned && widening && close) {
                parent[root(j)] = root(i);
            }
        }
    }
    // Groups keep the order of their largest member (labels are sorted by area).
    std::vector<std::vector<int>> groups;
    std::vector<int> group_of(labels.size(), -1);
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const std::size_t r = root(i);
        if (group_of[r] < 0) {
            group_of[r] = static_cast<int>(groups.size());
            groups.emplace_back();
        }
        groups[static_cast<std::size_t>(group_of[r])].push_back(labels[i]);
    }
    // Rank groups by total area so that a whole cone counts as one large candidate.
    const auto total_area = [this](const std::vector<int>& members) {
        int area = 0;
        for (const int label : members) {
            area += stats_.at<int>(label, cv::CC_STAT_AREA);
        }
        return area;
    };
    std::stable_sort(groups.begin(), groups.end(),
                     [&total_area](const std::vector<int>& a, const std::vector<int>& b) {
                         return total_area(a) > total_area(b);
                     });
    return groups;
}

Detection Detector::evaluate(const std::vector<int>& members, const ScaleMap& map,
                             const std::string& stem) {
    const int label = members.front();
    cv::Rect box = component_box(label);
    for (const int member : members) {
        box |= component_box(member);
    }

    // Work on the bounding box of this blob only. The original openCIA compared the whole
    // label image for every blob, which made the cost (blobs x image size).
    // The 1-pixel zero border keeps contours of blobs that touch the box edge closed.
    region_.create(box.height + 2, box.width + 2, CV_8UC1);
    region_.setTo(0);
    cv::Mat inner = region_(cv::Rect(1, 1, box.width, box.height));
    cv::compare(labels_(box), cv::Scalar::all(label), inner, cv::CMP_EQ);
    for (std::size_t i = 1; i < members.size(); ++i) {
        cv::compare(labels_(box), cv::Scalar::all(members[i]), canvas_, cv::CMP_EQ);
        cv::bitwise_or(inner, canvas_, inner);
    }
    const cv::Point origin = box.tl() - cv::Point(1, 1);

    // Hu moments describe the blob as it is (holes included).
    const HuMoments hu = compute_hu_moments(region_);
    if (members.size() > 1) {
        fill_vertical_gaps(inner);
    }

    contours_.clear();
    cv::findContours(region_, contours_, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE, origin);
    // One 8-connected component has exactly one outer contour; take the longest defensively.
    const auto longest =
        std::max_element(contours_.begin(), contours_.end(),
                         [](const std::vector<cv::Point>& a, const std::vector<cv::Point>& b) {
                             return a.size() < b.size();
                         });
    static const std::vector<cv::Point> kEmpty;
    const std::vector<cv::Point>& contour = longest == contours_.end() ? kEmpty : *longest;
    hull_.clear();
    if (!contour.empty()) {
        cv::convexHull(contour, hull_);
    }

    // The shape models describe the outline, so they are scored against the silhouette:
    // highlights, printed text or stripes inside the object then do not lower the score.
    int silhouette_area = stats_.at<int>(label, cv::CC_STAT_AREA);
    if (longest != contours_.end()) {
        region_.setTo(0);
        cv::drawContours(region_, contours_, static_cast<int>(longest - contours_.begin()),
                         cv::Scalar(255), cv::FILLED, cv::LINE_8, cv::noArray(), INT_MAX, -origin);
        silhouette_area = cv::countNonZero(region_);
    }

    // A single component reports its own pixels; merged cone bands report the silhouette.
    double area = stats_.at<int>(label, cv::CC_STAT_AREA);
    cv::Point2d centroid(centroids_.at<double>(label, 0), centroids_.at<double>(label, 1));
    if (members.size() > 1) {
        const cv::Moments moments = cv::moments(region_, true);
        area = moments.m00;
        if (moments.m00 > 0.0) {
            centroid = cv::Point2d(moments.m10 / moments.m00 + origin.x,
                                   moments.m01 / moments.m00 + origin.y);
        }
    }

    internal::BlobView blob;
    blob.contour = &contour;
    blob.hull = &hull_;
    blob.region = &region_;
    blob.region_origin = origin;
    blob.area = silhouette_area;
    blob.image_size = map.processed_size;
    blob.hu = hu;

    internal::ShapeFit fit;
    try {
        fit = internal::fit_shape(blob, params_.shape, canvas_);
    } catch (const cv::Exception& error) {
        // A degenerate blob must not abort the whole frame.
        fit.reason = RejectReason::kFitFailed;
        log(params_.debug.log_level, LogLevel::kDebug,
            "label " + std::to_string(label) + ": fit threw: " + error.what());
    }

    Detection detection;
    detection.kind = DetectionKind::kShape;
    detection.shape = params_.shape.type;
    detection.label = label;
    detection.reject_reason = fit.reason;
    detection.score = fit.score;
    detection.aspect_ratio = fit.aspect_ratio;
    detection.area_px = map.area(area);
    detection.centroid_px = map.point(centroid);
    detection.offset_px = to_center_offset(detection.centroid_px, map.original_size);
    detection.bounding_box_px = map.box(box);
    detection.hu_moments = blob.hu;
    if (!contour.empty()) {
        const double contour_area = cv::contourArea(contour);
        const double hull_area = cv::contourArea(hull_);
        const double perimeter = cv::arcLength(contour, true);
        detection.solidity = hull_area > 0.0 ? contour_area / hull_area : 0.0;
        detection.circularity =
            perimeter > 0.0 ? 4.0 * kPi * contour_area / (perimeter * perimeter) : 0.0;
    }

    if (!stem.empty() && !debug_directory_.empty()) {
        save_candidate_image(blob, fit, stem, label);
    }

    // Convert the model and the contour to original-image pixels.
    detection.model.type = fit.model.type;
    if (fit.model.type == ShapeModel::Type::kEllipse) {
        const double inverse = 1.0 / map.scale();
        detection.model.ellipse =
            cv::RotatedRect(map.point(fit.model.ellipse.center),
                            cv::Size2f(static_cast<float>(fit.model.ellipse.size.width * inverse),
                                       static_cast<float>(fit.model.ellipse.size.height * inverse)),
                            fit.model.ellipse.angle);
    }
    detection.model.polygon.reserve(fit.model.polygon.size());
    for (const cv::Point2f& corner : fit.model.polygon) {
        detection.model.polygon.push_back(map.point(corner));
    }
    detection.contour_px.reserve(contour.size());
    for (const cv::Point& point : contour) {
        detection.contour_px.push_back(
            map.point(cv::Point2f(static_cast<float>(point.x), static_cast<float>(point.y))));
    }
    return detection;
}

void Detector::save_candidate_image(const internal::BlobView& blob, const internal::ShapeFit& fit,
                                    const std::string& stem, int label) const {
    // White blob, green model outline and the verdict, like the eliminated-object images of
    // the original openCIA.
    cv::Mat image;
    cv::cvtColor(*blob.region, image, cv::COLOR_GRAY2BGR);
    const cv::Point2f shift(static_cast<float>(-blob.region_origin.x),
                            static_cast<float>(-blob.region_origin.y));
    const cv::Scalar green(0, 255, 0);
    if (fit.model.type == ShapeModel::Type::kEllipse) {
        cv::ellipse(image,
                    cv::RotatedRect(fit.model.ellipse.center + shift, fit.model.ellipse.size,
                                    fit.model.ellipse.angle),
                    green, 1, cv::LINE_AA);
    } else if (fit.model.type == ShapeModel::Type::kPolygon) {
        std::vector<cv::Point> corners;
        corners.reserve(fit.model.polygon.size());
        for (const cv::Point2f& corner : fit.model.polygon) {
            corners.emplace_back(cvRound(corner.x + shift.x), cvRound(corner.y + shift.y));
        }
        cv::polylines(image, corners, true, green, 1, cv::LINE_AA);
    }
    const std::string verdict = std::string(to_string(fit.reason)) +
                                format(" score=%.3f aspect=%.2f", fit.score, fit.aspect_ratio);
    log(params_.debug.log_level, LogLevel::kTrace,
        "label " + std::to_string(label) + ": " + verdict);
    if (!internal::make_directories(debug_directory_)) {
        return;  // report() warns once about the folder.
    }
    const std::string name =
        stem + "_cand" + std::to_string(label) + "_" + to_string(fit.reason) + ".png";
    if (save_image(internal::join_path(debug_directory_, name), image) != Status::kOk) {
        log(params_.debug.log_level, LogLevel::kWarn, "cannot write " + name);
    }
}

void Detector::report(const cv::Mat& debug_image, const std::string& stem,
                      const DetectionResult& result) const {
    const LogLevel level = params_.debug.log_level;
    if (!result.ok()) {
        log(level, LogLevel::kError,
            result.source + ": " + to_string(result.status) + ": " + result.message);
        return;
    }
    log(level, LogLevel::kInfo, summary_line(result));
    if (level < LogLevel::kDebug) {
        return;
    }
    for (std::size_t i = 0; i < result.detections.size(); ++i) {
        log(level, LogLevel::kDebug, detail_line(result.detections[i], static_cast<int>(i) + 1));
        log(level, LogLevel::kTrace, trace_line(result.detections[i]));
    }
    for (const Detection& rejected : result.rejected) {
        log(level, LogLevel::kDebug, detail_line(rejected, 0));
        log(level, LogLevel::kTrace, trace_line(rejected));
    }
    std::ostringstream counts;
    counts << "  components=" << result.component_count << " noise=" << result.noise_count
           << " skipped=" << result.skipped_count << format(" scale=%.3f", result.processing_scale)
           << format(" | decode %.1f ms, color %.1f ms", result.timing.decode_ms,
                     result.timing.color_ms)
           << format(", components %.1f ms, shapes %.1f ms", result.timing.components_ms,
                     result.timing.shapes_ms);
    log(level, LogLevel::kDebug, counts.str());

    if (debug_directory_.empty() || debug_image.empty()) {
        log(level, LogLevel::kDebug,
            "  debug images are not saved: set debug.output_dir for in-memory images");
        return;
    }
    if (!internal::make_directories(debug_directory_)) {
        log(level, LogLevel::kWarn, "cannot create debug folder " + debug_directory_);
        return;
    }
    DrawOptions options;
    options.draw_rejected = true;
    const std::string annotated = internal::join_path(debug_directory_, stem + "_opencia.jpg");
    if (save_image(annotated, opencia::annotate(debug_image, result, options)) == Status::kOk) {
        log(level, LogLevel::kDebug, "  saved " + annotated);
    } else {
        log(level, LogLevel::kWarn, "cannot write " + annotated);
    }
    if (level >= LogLevel::kTrace) {
        const std::string mask_path = internal::join_path(debug_directory_, stem + "_mask.png");
        if (save_image(mask_path, mask_) == Status::kOk) {
            log(level, LogLevel::kTrace, "  saved " + mask_path);
        } else {
            log(level, LogLevel::kWarn, "cannot write " + mask_path);
        }
    }
}

DetectionResult detect(const cv::Mat& image, const DetectorParams& params) {
    Detector detector(params);
    return detector.detect(image);
}

DetectionResult detect_file(const std::string& path, const DetectorParams& params) {
    Detector detector(params);
    return detector.detect_file(path);
}

}  // namespace opencia
