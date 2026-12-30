#include "opencia/color.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <opencv2/imgproc.hpp>
#include <string>

#include "internal.hpp"

namespace opencia {

namespace {

constexpr int kHueCount = 180;  // 8-bit OpenCV hue covers 0..179 (degrees / 2).

int clamp_channel(int value, int max_value) {
    return std::clamp(value, 0, max_value);
}

int scaled_kernel(int kernel_px, double scale) {
    return static_cast<int>(std::lround(kernel_px * scale));
}

}  // namespace

bool HsvRange::is_valid() const {
    const auto in = [](int value, int max_value) { return value >= 0 && value <= max_value; };
    return in(h_min, kHueCount - 1) && in(h_max, kHueCount - 1) && in(s_min, 255) &&
           in(s_max, 255) && in(v_min, 255) && in(v_max, 255) && s_min <= s_max && v_min <= v_max;
}

bool HsvRange::contains(const cv::Vec3b& hsv) const {
    const int h = hsv[0];
    const bool hue_ok = wraps_hue() ? (h >= h_min || h <= h_max) : (h >= h_min && h <= h_max);
    return hue_ok && hsv[1] >= s_min && hsv[1] <= s_max && hsv[2] >= v_min && hsv[2] <= v_max;
}

namespace presets {

HsvRange red() {
    return {160, 10, 80, 255, 100, 255};
}
HsvRange orange() {
    return {5, 22, 120, 255, 100, 255};
}
HsvRange yellow() {
    return {20, 35, 100, 255, 100, 255};
}
HsvRange green() {
    return {40, 85, 70, 255, 50, 255};
}
HsvRange blue() {
    return {95, 130, 100, 255, 50, 255};
}
HsvRange white() {
    return {0, 179, 0, 40, 200, 255};
}

bool find(const std::string& name, HsvRange& range) {
    std::string key = name;
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::pair<const char*, HsvRange (*)()> kPresets[] = {
        {"red", &red},     {"orange", &orange}, {"yellow", &yellow},
        {"green", &green}, {"blue", &blue},     {"white", &white},
    };
    for (const auto& [preset_name, factory] : kPresets) {
        if (key == preset_name) {
            range = factory();
            return true;
        }
    }
    return false;
}

}  // namespace presets

namespace internal {

void make_color_mask(const cv::Mat& hsv, const std::vector<HsvRange>& ranges, cv::Mat& mask,
                     cv::Mat& scratch) {
    CV_Assert(hsv.type() == CV_8UC3);
    mask.create(hsv.size(), CV_8UC1);
    if (ranges.empty()) {
        mask.setTo(0);
        return;
    }
    // Every range contributes one hue interval, or two when it wraps through 0. The first
    // interval is written straight into the mask; later ones are OR-ed in.
    bool first = true;
    const auto add_interval = [&](const HsvRange& range, int h_low, int h_high) {
        cv::Mat& target = first ? mask : scratch;
        cv::inRange(hsv, cv::Scalar(h_low, range.s_min, range.v_min),
                    cv::Scalar(h_high, range.s_max, range.v_max), target);
        if (!first) {
            cv::bitwise_or(mask, scratch, mask);
        }
        first = false;
    };
    for (const HsvRange& range : ranges) {
        if (range.wraps_hue()) {
            add_interval(range, range.h_min, kHueCount - 1);
            add_interval(range, 0, range.h_max);
        } else {
            add_interval(range, range.h_min, range.h_max);
        }
    }
}

}  // namespace internal

void make_color_mask(const cv::Mat& hsv, const std::vector<HsvRange>& ranges, cv::Mat& mask) {
    cv::Mat scratch;
    internal::make_color_mask(hsv, ranges, mask, scratch);
}

void apply_morphology(cv::Mat& mask, const ColorFilter& filter, double scale) {
    // Square kernels are separable, which keeps the cost linear in the kernel side.
    const int open_size = scaled_kernel(filter.open_kernel_px, scale);
    if (open_size >= 2) {
        cv::morphologyEx(mask, mask, cv::MORPH_OPEN,
                         cv::getStructuringElement(cv::MORPH_RECT, {open_size, open_size}));
    }
    const int close_size = scaled_kernel(filter.close_kernel_px, scale);
    if (close_size >= 2) {
        cv::morphologyEx(mask, mask, cv::MORPH_CLOSE,
                         cv::getStructuringElement(cv::MORPH_RECT, {close_size, close_size}));
    }
}

HsvRange suggest_hsv_range(const std::vector<cv::Vec3b>& samples, int hue_margin, int sv_margin) {
    HsvRange range;
    if (samples.empty()) {
        return range;
    }
    hue_margin = clamp_channel(hue_margin, kHueCount - 1);
    sv_margin = clamp_channel(sv_margin, 255);
    std::vector<int> hues;
    hues.reserve(samples.size());
    int s_low = 255;
    int s_high = 0;
    int v_low = 255;
    int v_high = 0;
    for (const cv::Vec3b& sample : samples) {
        hues.push_back(sample[0] % kHueCount);
        s_low = std::min<int>(s_low, sample[1]);
        s_high = std::max<int>(s_high, sample[1]);
        v_low = std::min<int>(v_low, sample[2]);
        v_high = std::max<int>(v_high, sample[2]);
    }
    std::sort(hues.begin(), hues.end());
    hues.erase(std::unique(hues.begin(), hues.end()), hues.end());

    // The shortest arc covering every hue is the circle minus its largest empty gap.
    // The gap after the last hue wraps around to the first one.
    const int count = static_cast<int>(hues.size());
    int gap_after = count - 1;
    int largest_gap = hues.front() + kHueCount - hues.back();
    for (int i = 0; i + 1 < count; ++i) {
        const int gap = hues[i + 1] - hues[i];
        if (gap > largest_gap) {
            largest_gap = gap;
            gap_after = i;
        }
    }
    const int arc_start = hues[(gap_after + 1) % count];
    const int arc_end = hues[gap_after];
    const int arc_length = kHueCount - largest_gap;

    if (arc_length + 2 * hue_margin >= kHueCount - 1) {
        range.h_min = 0;
        range.h_max = kHueCount - 1;
    } else {
        range.h_min = (arc_start - hue_margin + kHueCount) % kHueCount;
        range.h_max = (arc_end + hue_margin) % kHueCount;
    }
    range.s_min = clamp_channel(s_low - sv_margin, 255);
    range.s_max = clamp_channel(s_high + sv_margin, 255);
    range.v_min = clamp_channel(v_low - sv_margin, 255);
    range.v_max = clamp_channel(v_high + sv_margin, 255);
    return range;
}

double mean_brightness(const cv::Mat& image) {
    if (image.empty() || image.depth() != CV_8U) {
        return -1.0;
    }
    const int channels = image.channels();
    if (channels != 1 && channels != 3 && channels != 4) {
        return -1.0;
    }
    // HSV value is max(B, G, R); summing it directly skips the hue and saturation math of
    // cv::cvtColor. A 64-bit sum cannot overflow for any realistic image size.
    std::uint64_t sum = 0;
    for (int y = 0; y < image.rows; ++y) {
        const std::uint8_t* row = image.ptr<std::uint8_t>(y);
        if (channels == 1) {
            for (int x = 0; x < image.cols; ++x) {
                sum += row[x];
            }
            continue;
        }
        for (int x = 0; x < image.cols; ++x) {
            const std::uint8_t* pixel = row + static_cast<std::ptrdiff_t>(x) * channels;
            sum += std::max(pixel[0], std::max(pixel[1], pixel[2]));
        }
    }
    return static_cast<double>(sum) / static_cast<double>(image.total());
}

}  // namespace opencia
