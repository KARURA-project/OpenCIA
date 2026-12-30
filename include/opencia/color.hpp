// Color segmentation: HSV ranges, binary masks and brightness.
#pragma once

#include <opencv2/core.hpp>
#include <string>
#include <vector>

namespace opencia {

/// @brief An inclusive HSV box in OpenCV 8-bit units: H in [0, 179], S and V in [0, 255].
///
/// Hue is circular. When h_min > h_max the range wraps through 0, so {170, 10} accepts
/// 170..179 and 0..10, which is how red is usually selected.
struct HsvRange {
    int h_min = 0;    ///< Lowest hue (0-179).
    int h_max = 179;  ///< Highest hue (0-179); smaller than h_min means the range wraps.
    int s_min = 0;    ///< Lowest saturation (0-255).
    int s_max = 255;  ///< Highest saturation (0-255).
    int v_min = 0;    ///< Lowest value/brightness (0-255).
    int v_max = 255;  ///< Highest value/brightness (0-255).

    /// @brief True when the hue range wraps through 0 (h_min > h_max).
    bool wraps_hue() const {
        return h_min > h_max;
    }

    /// @brief True when every bound is inside its channel range and min <= max for S and V.
    bool is_valid() const;

    /// @brief True when the 8-bit HSV pixel @p hsv lies inside the range.
    bool contains(const cv::Vec3b& hsv) const;
};

/// Starting points for common target colors. Lighting changes HSV a lot, so tune them on
/// real pictures with `opencia_cli pick` or `opencia_cli tune`.
namespace presets {
HsvRange red();     ///< H 160..10 (wraps), S 80..255, V 100..255.
HsvRange orange();  ///< H 5..22, S 120..255, V 100..255 (traffic cones).
HsvRange yellow();  ///< H 20..35, S 100..255, V 100..255.
HsvRange green();   ///< H 40..85, S 70..255, V 50..255.
HsvRange blue();    ///< H 95..130, S 100..255, V 50..255.
HsvRange white();   ///< Any hue, S 0..40, V 200..255.

/// @brief Look a preset up by name ("red", "orange", ...).
/// @return false when the name is unknown; @p range is then unchanged.
bool find(const std::string& name, HsvRange& range);
}  // namespace presets

/// @brief How pixels are selected before shape analysis.
struct ColorFilter {
    /// A pixel is foreground when it lies in at least one range (union).
    std::vector<HsvRange> ranges{presets::red()};
    /// Side of the square kernel of a morphological opening, in original-image pixels.
    /// Removes specks smaller than the kernel. 0 or 1 disables it.
    int open_kernel_px = 0;
    /// Side of the square kernel of a morphological closing, in original-image pixels.
    /// Bridges gaps narrower than the kernel, e.g. the white stripes of a traffic cone.
    /// 0 or 1 disables it.
    int close_kernel_px = 0;
};

/// @brief Build a binary mask (CV_8UC1, 255 = selected) from an 8-bit HSV image.
/// @param hsv Image converted with cv::COLOR_BGR2HSV (CV_8UC3).
/// @param ranges Ranges to combine; an empty list gives an all-zero mask.
/// @param mask Output mask; reused when it already has the right size and type.
void make_color_mask(const cv::Mat& hsv, const std::vector<HsvRange>& ranges, cv::Mat& mask);

/// @brief Apply the opening and closing of a ColorFilter to @p mask in place.
/// @param mask Binary mask modified in place.
/// @param filter Opening and closing settings.
/// @param scale Processing scale; the kernel sizes are multiplied by it so that they keep
///        their size in original-image pixels.
void apply_morphology(cv::Mat& mask, const ColorFilter& filter, double scale = 1.0);

/// @brief Suggest the smallest HSV range that contains all @p samples, plus margins.
///
/// Hue is treated as a circle: the result starts after the largest empty arc between
/// sample hues, so samples at 178 and 3 give a wrapping range instead of 3..178.
/// Negative margins are treated as zero. Large margins saturate at the channel limits.
/// @param samples 8-bit HSV pixels, e.g. collected by clicking on the target.
/// @param hue_margin Added on both sides of the hue arc (OpenCV hue units).
/// @param sv_margin Added on both sides of the saturation and value spans.
/// @return The full range when @p samples is empty.
HsvRange suggest_hsv_range(const std::vector<cv::Vec3b>& samples, int hue_margin = 5,
                           int sv_margin = 30);

/// @brief Mean HSV value (brightness) of an image: the mean of max(B, G, R) over all pixels.
///
/// Gives the same number as averaging the V channel of cv::COLOR_BGR2HSV, but without the
/// hue and saturation math. For speed on large files, load the image with a decode
/// reduction (see load_image in io.hpp).
/// @param image CV_8UC1, CV_8UC3 (BGR) or CV_8UC4 (BGRA). Alpha is ignored.
/// @return Mean brightness in [0, 255], or -1 when the image is empty or not 8-bit.
double mean_brightness(const cv::Mat& image);

}  // namespace opencia
