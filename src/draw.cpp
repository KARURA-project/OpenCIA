#include "opencia/draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <opencv2/imgproc.hpp>
#include <string>
#include <vector>

namespace opencia {

namespace {

const cv::Scalar kShapeColor(0, 210, 0);       // Green: accepted shape match.
const cv::Scalar kLargeColor(255, 0, 255);     // Magenta: accepted large blob.
const cv::Scalar kRejectColor(150, 150, 150);  // Gray: rejected candidate.
const cv::Scalar kModelColor(0, 230, 255);     // Yellow: fitted model.
const cv::Scalar kCentroidColor(0, 0, 255);    // Red: centroid.
const cv::Scalar kTextColor(0, 0, 0);          // Black text on the colored label.

// How many extra positions above and below a box draw_label() tries before giving up.
constexpr int kExtraLabelSlots = 4;

struct Style {
    double sx = 1.0;  // Canvas pixels per original pixel.
    double sy = 1.0;
    double font_scale = 0.5;
    int thickness = 1;
};

cv::Point to_canvas(const cv::Point2d& point, const Style& style) {
    // Same pixel-center convention as the detector's scale map.
    return {static_cast<int>(std::lround((point.x + 0.5) * style.sx - 0.5)),
            static_cast<int>(std::lround((point.y + 0.5) * style.sy - 0.5))};
}

cv::Scalar color_of(const Detection& detection) {
    return !detection.accepted()                         ? kRejectColor
           : detection.kind == DetectionKind::kLargeBlob ? kLargeColor
                                                         : kShapeColor;
}

// Canvas rectangle of the bounding box (inclusive pixel corners).
cv::Rect canvas_box(const Detection& detection, const Style& style) {
    const cv::Rect2d& box = detection.bounding_box_px;
    const cv::Point top_left(static_cast<int>(std::floor(box.x * style.sx)),
                             static_cast<int>(std::floor(box.y * style.sy)));
    const cv::Point bottom_right(static_cast<int>(std::ceil((box.x + box.width) * style.sx)),
                                 static_cast<int>(std::ceil((box.y + box.height) * style.sy)));
    return {top_left, bottom_right};
}

// Place a label like YOLO: above the box, else inside its top edge, else below it, else
// further away. A position that overlaps an earlier label is skipped. Labels that must be shown
// (accepted detections) fall back to the first position; optional ones (rejected) are dropped.
void draw_label(cv::Mat& image, const std::string& text, const cv::Rect& box,
                const cv::Scalar& color, bool required, const Style& style,
                std::vector<cv::Rect>& used) {
    int baseline = 0;
    const cv::Size text_size = cv::getTextSize(text, cv::FONT_HERSHEY_SIMPLEX, style.font_scale,
                                               style.thickness, &baseline);
    const int pad = std::max(2, style.thickness * 2);
    const cv::Size size(text_size.width + 2 * pad, text_size.height + baseline + 2 * pad);
    const int left = std::clamp(box.x, 0, std::max(0, image.cols - size.width));
    // Above, inside, below; then further up and down one label height at a time.
    std::vector<int> candidates = {box.y - size.height, box.y, box.y + box.height};
    for (int step = 1; step <= kExtraLabelSlots; ++step) {
        candidates.push_back(box.y - (step + 1) * size.height);
        candidates.push_back(box.y + box.height + step * size.height);
    }
    cv::Rect chosen;
    for (const int top : candidates) {
        const cv::Rect place(left, top, size.width, size.height);
        if (top < 0 || top + size.height > image.rows) {
            continue;
        }
        const bool free = std::none_of(used.begin(), used.end(), [&place](const cv::Rect& other) {
            return (place & other).area() > 0;
        });
        if (free) {
            chosen = place;
            break;
        }
    }
    if (chosen.area() == 0) {
        if (!required) {
            return;
        }
        chosen = cv::Rect(left,
                          std::clamp(box.y - size.height, 0, std::max(0, image.rows - size.height)),
                          size.width, size.height);
    }
    used.push_back(chosen);
    cv::rectangle(image, chosen, color, cv::FILLED);
    cv::putText(image, text, {chosen.x + pad, chosen.y + pad + text_size.height},
                cv::FONT_HERSHEY_SIMPLEX, style.font_scale, kTextColor, style.thickness,
                cv::LINE_AA);
}

void draw_graphics(cv::Mat& image, const Detection& detection, const DrawOptions& options,
                   const Style& style) {
    const cv::Scalar color = color_of(detection);
    const int line = detection.accepted() ? style.thickness : std::max(1, style.thickness / 2);

    if (options.draw_contour && detection.contour_px.size() > 1) {
        std::vector<cv::Point> contour;
        contour.reserve(detection.contour_px.size());
        for (const cv::Point2f& point : detection.contour_px) {
            contour.push_back(to_canvas(point, style));
        }
        cv::polylines(image, contour, true, color, 1, cv::LINE_8);
    }
    if (options.draw_model) {
        if (detection.model.type == ShapeModel::Type::kEllipse) {
            const cv::RotatedRect& ellipse = detection.model.ellipse;
            const cv::RotatedRect scaled(
                to_canvas(ellipse.center, style),
                cv::Size2f(static_cast<float>(ellipse.size.width * style.sx),
                           static_cast<float>(ellipse.size.height * style.sy)),
                ellipse.angle);
            cv::ellipse(image, scaled, kModelColor, line, cv::LINE_AA);
        } else if (detection.model.type == ShapeModel::Type::kPolygon) {
            std::vector<cv::Point> corners;
            corners.reserve(detection.model.polygon.size());
            for (const cv::Point2f& corner : detection.model.polygon) {
                corners.push_back(to_canvas(corner, style));
            }
            cv::polylines(image, corners, true, kModelColor, line, cv::LINE_AA);
        }
    }
    if (options.draw_box) {
        const cv::Rect box = canvas_box(detection, style);
        cv::rectangle(image, box.tl(), box.br() - cv::Point(1, 1), color, line, cv::LINE_8);
    }
    if (options.draw_centroid) {
        cv::circle(image, to_canvas(detection.centroid_px, style), std::max(2, line * 2),
                   kCentroidColor, cv::FILLED, cv::LINE_AA);
    }
}

}  // namespace

std::string format_label(const Detection& detection, int rank) {
    char buffer[160];
    const std::string prefix = rank > 0 ? "#" + std::to_string(rank) + " " : std::string();
    const double x = detection.centroid_px.x;
    const double y = detection.centroid_px.y;
    if (detection.kind == DetectionKind::kLargeBlob) {
        std::snprintf(buffer, sizeof(buffer), "large blob (%.0f, %.0f)", x, y);
    } else {
        const char* name = detection.shape == Shape::kAny ? "blob" : to_string(detection.shape);
        std::snprintf(buffer, sizeof(buffer), "%s %.1f%% (%.0f, %.0f)", name,
                      detection.score * 100.0, x, y);
    }
    std::string label = prefix + buffer;
    if (!detection.accepted()) {
        label += std::string(" [") + to_string(detection.reject_reason) + "]";
    }
    return label;
}

void draw_detections(cv::Mat& image, const DetectionResult& result, const DrawOptions& options) {
    if (image.empty() || result.image_size.area() <= 0) {
        return;
    }
    if (image.channels() == 1) {
        cv::cvtColor(image, image, cv::COLOR_GRAY2BGR);
    }
    Style style;
    style.sx = static_cast<double>(image.cols) / result.image_size.width;
    style.sy = static_cast<double>(image.rows) / result.image_size.height;
    const int short_side = std::min(image.cols, image.rows);
    style.thickness =
        options.thickness > 0 ? options.thickness : std::max(1, (short_side + 180) / 360);
    style.font_scale =
        options.font_scale > 0.0 ? options.font_scale : std::max(0.4, short_side / 900.0);

    // Graphics first (rejected below accepted), labels last so that no line crosses them.
    if (options.draw_rejected) {
        for (const Detection& rejected : result.rejected) {
            draw_graphics(image, rejected, options, style);
        }
    }
    for (std::size_t i = result.detections.size(); i-- > 0;) {
        draw_graphics(image, result.detections[i], options, style);
    }
    if (!options.draw_label) {
        return;
    }
    // Labels in priority order: the best detection claims its place first.
    std::vector<cv::Rect> used;
    for (std::size_t i = 0; i < result.detections.size(); ++i) {
        const Detection& detection = result.detections[i];
        draw_label(image, format_label(detection, static_cast<int>(i) + 1),
                   canvas_box(detection, style), color_of(detection), true, style, used);
    }
    if (options.draw_rejected) {
        for (const Detection& rejected : result.rejected) {
            draw_label(image, format_label(rejected, 0), canvas_box(rejected, style),
                       color_of(rejected), false, style, used);
        }
    }
}

cv::Mat annotate(const cv::Mat& image, const DetectionResult& result, const DrawOptions& options) {
    cv::Mat canvas;
    if (image.channels() == 1) {
        cv::cvtColor(image, canvas, cv::COLOR_GRAY2BGR);
    } else if (image.channels() == 4) {
        cv::cvtColor(image, canvas, cv::COLOR_BGRA2BGR);
    } else {
        canvas = image.clone();
    }
    draw_detections(canvas, result, options);
    return canvas;
}

}  // namespace opencia
