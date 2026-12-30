// File input/output: images, parameter files and camera capture.
#pragma once

#include <opencv2/core.hpp>
#include <string>

#include "opencia/common.hpp"
#include "opencia/detector.hpp"

namespace opencia {

/// @brief An image read by load_image().
struct LoadedImage {
    cv::Mat image;             ///< Decoded BGR image (CV_8UC3).
    cv::Size original_size;    ///< Size of the image stored in the file.
    int decode_reduction = 1;  ///< 1, 2, 4 or 8: image is original_size / reduction.
};

/// @brief Read an image file. Paths are UTF-8 on every platform (also on Windows).
///
/// With @p decode_reduction > 1, JPEG files are decoded directly at 1/2, 1/4 or 1/8 size
/// (libjpeg DCT scaling, several times faster than a full decode); other formats are
/// decoded fully and then reduced with area averaging.
/// @param path UTF-8 input file path.
/// @param out Decoded image and original dimensions.
/// @param decode_reduction 1, 2, 4 or 8.
Status load_image(const std::string& path, LoadedImage& out, int decode_reduction = 1);

/// @brief Write an image; the format follows the extension (.jpg, .png, ...).
/// Paths are UTF-8 on every platform.
Status save_image(const std::string& path, const cv::Mat& image);

/// @brief Read DetectorParams from a YAML, JSON or XML file written by save_params().
///
/// Missing keys keep their defaults; for the shape, the defaults are those of
/// ShapeParams::defaults_for(type).
/// @param path UTF-8 parameter file path.
/// @param params Detector settings populated from the file.
/// @param error Receives a description when the call fails (may be null).
Status load_params(const std::string& path, DetectorParams& params, std::string* error = nullptr);

/// @brief Write DetectorParams; the format follows the extension (.yaml, .json, .xml).
Status save_params(const std::string& path, const DetectorParams& params);

/// @brief Camera used by capture_still().
enum class CaptureBackend : std::uint8_t {
    kAuto = 0,  ///< rpicam (Raspberry Pi camera stack) if installed, otherwise OpenCV.
    kRpicam,    ///< rpicam-jpeg / rpicam-still (or the older libcamera-* names).
    kOpenCv,    ///< cv::VideoCapture (USB / built-in cameras on Linux, Windows, macOS).
};

/// @brief Options of capture_still().
/// Set both dimensions to zero for the camera default or both to positive pixel counts.
/// Other pairs return Status::kInvalidParams before opening the camera.
struct CaptureOptions {
    CaptureBackend backend = CaptureBackend::kAuto;  ///< Camera stack to use.
    int width = 0;          ///< Requested width; 0 keeps the camera default.
    int height = 0;         ///< Requested height; 0 keeps the camera default.
    int camera_index = 0;   ///< kOpenCv: device index.
    int warmup_frames = 5;  ///< kOpenCv: frames dropped while auto exposure settles.
    int timeout_ms = 1;     ///< kRpicam: value of `-t` (time before the capture).
};

/// @brief Take one picture and save it to @p path.
///
/// On a Raspberry Pi this runs `rpicam-jpeg -n -t <timeout> -o <path>`, like the original
/// openCIA::TakePicture. Elsewhere it uses cv::VideoCapture when the library was built with
/// OpenCV videoio, and returns Status::kNotSupported otherwise.
Status capture_still(const std::string& path, const CaptureOptions& options = CaptureOptions());

}  // namespace opencia
