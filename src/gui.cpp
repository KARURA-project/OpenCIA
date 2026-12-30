#include "opencia/gui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>
#include <string>
#include <vector>

#include "opencia/draw.hpp"
#include "opencia/io.hpp"

namespace opencia {

namespace {

constexpr int kKeyEscape = 27;
constexpr int kPollMs = 30;

// Large camera images are shown scaled; clicks are mapped back with the same factor.
double display_scale(cv::Size size, int max_display_size) {
    const int longest = std::max(size.width, size.height);
    return max_display_size > 0 && longest > max_display_size
               ? static_cast<double>(max_display_size) / longest
               : 1.0;
}

cv::Mat fit_to_display(const cv::Mat& image, double scale) {
    if (scale >= 1.0) {
        return image;
    }
    cv::Mat shown;
    cv::resize(image, shown, {}, scale, scale, cv::INTER_AREA);
    return shown;
}

bool is_exit_key(int key) {
    const int code = key & 0xFF;
    return key >= 0 && (code == kKeyEscape || code == 'q' || code == '\r' || code == '\n');
}

bool window_closed(const std::string& name) {
    return cv::getWindowProperty(name, cv::WND_PROP_VISIBLE) < 1.0;
}

cv::Point to_image(int x, int y, double scale, cv::Size size) {
    return {std::clamp(static_cast<int>(x / scale), 0, size.width - 1),
            std::clamp(static_cast<int>(y / scale), 0, size.height - 1)};
}

std::string describe_range(const HsvRange& range) {
    char text[128];
    std::snprintf(text, sizeof(text),
                  "{ h_min: %d, h_max: %d, s_min: %d, s_max: %d, v_min: %d, v_max: %d }",
                  range.h_min, range.h_max, range.s_min, range.s_max, range.v_min, range.v_max);
    return text;
}

void print_detection(const Detection& detection, int rank) {
    std::printf("%s\n", format_label(detection, rank).c_str());
    std::printf("  kind=%s reason=%s area=%.0f aspect=%.2f solidity=%.3f circularity=%.3f\n",
                to_string(detection.kind), to_string(detection.reject_reason), detection.area_px,
                detection.aspect_ratio, detection.solidity, detection.circularity);
    std::printf("  centroid=(%.1f, %.1f) offset=(%+.1f, %+.1f) box=(%.0f, %.0f, %.0f, %.0f)\n",
                detection.centroid_px.x, detection.centroid_px.y, detection.offset_px.x,
                detection.offset_px.y, detection.bounding_box_px.x, detection.bounding_box_px.y,
                detection.bounding_box_px.width, detection.bounding_box_px.height);
    std::printf("  template_hu_moments: [");
    for (std::size_t i = 0; i < detection.hu_moments.size(); ++i) {
        std::printf("%s%.10g", i == 0 ? "" : ", ", detection.hu_moments[i]);
    }
    std::printf("]\n");
    std::fflush(stdout);
}

}  // namespace

HsvRange run_hsv_picker(const cv::Mat& image, int max_display_size) {
    const std::string window = "openCIA HSV picker";
    const std::string mask_window = "openCIA HSV picker - mask";
    struct State {
        cv::Mat hsv;
        double scale = 1.0;
        std::vector<cv::Vec3b> samples;
        bool dirty = true;
    } state;
    cv::cvtColor(image, state.hsv, cv::COLOR_BGR2HSV);
    state.scale = display_scale(image.size(), max_display_size);
    const cv::Mat shown = fit_to_display(image, state.scale);

    cv::namedWindow(window, cv::WINDOW_AUTOSIZE);
    cv::namedWindow(mask_window, cv::WINDOW_AUTOSIZE);
    // Side by side, so that the mask never covers the image that receives the clicks.
    cv::moveWindow(window, 0, 0);
    cv::moveWindow(mask_window, shown.cols + 16, 0);
    cv::setMouseCallback(
        window,
        [](int event, int x, int y, int, void* data) {
            if (event != cv::EVENT_LBUTTONDOWN && event != cv::EVENT_RBUTTONDOWN) {
                return;
            }
            auto& picker = *static_cast<State*>(data);
            const cv::Point pixel = to_image(x, y, picker.scale, picker.hsv.size());
            const cv::Vec3b hsv = picker.hsv.at<cv::Vec3b>(pixel);
            const bool add = event == cv::EVENT_LBUTTONDOWN;
            std::printf("(%d, %d) HSV = [%d, %d, %d]%s\n", pixel.x, pixel.y, hsv[0], hsv[1], hsv[2],
                        add ? " added" : "");
            if (add) {
                picker.samples.push_back(hsv);
                picker.dirty = true;
                std::printf("  suggested range: %s\n",
                            describe_range(suggest_hsv_range(picker.samples)).c_str());
            }
            std::fflush(stdout);
        },
        &state);

    std::printf("Left click: add sample, right click: print only, r: reset, Esc/q/Enter: done\n");
    while (true) {
        cv::imshow(window, shown);
        if (state.dirty) {
            cv::Mat mask;
            if (!state.samples.empty()) {
                make_color_mask(state.hsv, {suggest_hsv_range(state.samples)}, mask);
            } else {
                mask = cv::Mat::zeros(state.hsv.size(), CV_8UC1);
            }
            cv::imshow(mask_window, fit_to_display(mask, state.scale));
            state.dirty = false;
        }
        const int key = cv::waitKey(kPollMs);
        if ((key & 0xFF) == 'r' && key >= 0) {
            state.samples.clear();
            state.dirty = true;
            std::printf("samples cleared\n");
        } else if (is_exit_key(key) || window_closed(window)) {
            break;
        }
    }
    cv::destroyWindow(window);
    cv::destroyWindow(mask_window);
    const HsvRange result = suggest_hsv_range(state.samples);
    std::printf("HSV range: %s\n", describe_range(result).c_str());
    return result;
}

DetectorParams run_detection_tuner(const cv::Mat& image, const DetectorParams& params,
                                   const std::string& save_stem, int max_display_size) {
    const std::string window = "openCIA tuner";
    struct State {
        Detector detector;
        DetectionResult result;
        double scale = 1.0;
        cv::Size image_size;
    } state;
    state.detector.set_params(params);
    state.scale = display_scale(image.size(), max_display_size);
    state.image_size = image.size();

    DetectorParams current = params;
    if (current.color.ranges.empty()) {
        current.color.ranges.emplace_back();
    }
    cv::namedWindow(window, cv::WINDOW_AUTOSIZE);
    struct Bar {
        const char* name;
        int max_value;
        int* field;
    };
    HsvRange& range = current.color.ranges.front();
    int score_percent = static_cast<int>(std::lround(current.shape.min_score * 100.0));
    int min_area = static_cast<int>(current.min_area_px);
    const std::vector<Bar> bars = {
        {"H min", 179, &range.h_min},         {"H max", 179, &range.h_max},
        {"S min", 255, &range.s_min},         {"S max", 255, &range.s_max},
        {"V min", 255, &range.v_min},         {"V max", 255, &range.v_max},
        {"min score %", 100, &score_percent}, {"min area", 20000, &min_area},
    };
    for (const Bar& bar : bars) {
        // No value pointer: it is deprecated; positions are polled with getTrackbarPos.
        cv::createTrackbar(bar.name, window, nullptr, bar.max_value);
        cv::setTrackbarPos(bar.name, window, std::clamp(*bar.field, 0, bar.max_value));
    }
    cv::setMouseCallback(
        window,
        [](int event, int x, int y, int, void* data) {
            if (event != cv::EVENT_LBUTTONDOWN) {
                return;
            }
            auto& tuner = *static_cast<State*>(data);
            const cv::Point pixel = to_image(x, y, tuner.scale, tuner.image_size);
            const cv::Mat& labels = tuner.detector.labels();
            if (labels.empty()) {
                return;
            }
            // Labels live at processing resolution.
            const cv::Point at(
                std::min(labels.cols - 1, pixel.x * labels.cols / tuner.image_size.width),
                std::min(labels.rows - 1, pixel.y * labels.rows / tuner.image_size.height));
            const int label = labels.at<int>(at);
            std::printf("click (%d, %d): ", pixel.x, pixel.y);
            if (label == 0) {
                std::printf("background\n");
            } else {
                bool found = false;
                for (std::size_t i = 0; i < tuner.result.detections.size() && !found; ++i) {
                    if (tuner.result.detections[i].label == label) {
                        print_detection(tuner.result.detections[i], static_cast<int>(i) + 1);
                        found = true;
                    }
                }
                for (const Detection& rejected : tuner.result.rejected) {
                    if (!found && rejected.label == label) {
                        print_detection(rejected, 0);
                        found = true;
                    }
                }
                if (!found) {
                    std::printf("blob %d is noise or beyond max_candidates\n", label);
                }
            }
            std::fflush(stdout);
        },
        &state);

    std::printf(
        "Click a blob for details. m: mask view, d: rejected candidates, s: save, "
        "Esc/q/Enter: done\n");
    bool dirty = true;
    bool show_mask = false;
    bool show_rejected = true;
    while (true) {
        for (const Bar& bar : bars) {
            const int position = cv::getTrackbarPos(bar.name, window);
            if (position != *bar.field) {
                *bar.field = position;
                dirty = true;
            }
        }
        if (dirty) {
            current.shape.min_score = score_percent / 100.0;
            current.min_area_px = min_area;
            state.detector.set_params(current);
            state.result = state.detector.detect(image);
            if (!state.result.ok()) {
                std::printf("%s: %s\n", to_string(state.result.status),
                            state.result.message.c_str());
            } else {
                std::printf("%zu detection(s), %zu rejected, %.1f ms\n",
                            state.result.detections.size(), state.result.rejected.size(),
                            state.result.timing.total_ms);
            }
            std::fflush(stdout);
        }
        if (dirty || show_mask) {
            cv::Mat base = image;
            if (show_mask && !state.detector.mask().empty()) {
                cv::resize(state.detector.mask(), base, image.size(), 0.0, 0.0, cv::INTER_NEAREST);
            }
            DrawOptions options;
            options.draw_rejected = show_rejected;
            cv::imshow(window, fit_to_display(annotate(base, state.result, options), state.scale));
            dirty = false;
        }
        const int key = cv::waitKey(kPollMs);
        const int code = key & 0xFF;
        if (key >= 0 && code == 'm') {
            show_mask = !show_mask;
            dirty = true;
        } else if (key >= 0 && code == 'd') {
            show_rejected = !show_rejected;
            dirty = true;
        } else if (key >= 0 && code == 's' && !save_stem.empty()) {
            DrawOptions options;
            options.draw_rejected = show_rejected;
            const std::string path = save_stem + "_opencia.jpg";
            const Status status = save_image(path, annotate(image, state.result, options));
            std::printf("%s %s\n", status == Status::kOk ? "saved" : "cannot write", path.c_str());
        } else if (is_exit_key(key) || window_closed(window)) {
            break;
        }
    }
    cv::destroyWindow(window);
    std::printf("color range: %s, min_score: %.2f, min_area_px: %d\n",
                describe_range(range).c_str(), current.shape.min_score, min_area);
    return current;
}

int show_detections(const cv::Mat& image, const DetectionResult& result,
                    const std::string& window_name, int wait_ms, int max_display_size) {
    const double scale = display_scale(image.size(), max_display_size);
    cv::imshow(window_name, fit_to_display(annotate(image, result), scale));
    return cv::waitKey(wait_ms);
}

}  // namespace opencia
