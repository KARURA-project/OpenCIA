// Shared definitions of openCIA: version, status codes and logging.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace opencia {

/// @brief Library version. CMakeLists.txt reads kVersionString from this line.
inline constexpr const char* kVersionString = "1.0.0";

/// @brief The circle constant. M_PI is not portable (MSVC needs _USE_MATH_DEFINES).
inline constexpr double kPi = 3.14159265358979323846;

/// @brief Result of a library call. Functions return a Status instead of throwing so that
/// flight software never terminates on a bad frame or a missing file.
enum class Status : std::uint8_t {
    kOk = 0,            ///< Success.
    kFileNotFound,      ///< The input file does not exist or cannot be opened.
    kDecodeFailed,      ///< The file exists but is not a decodable image.
    kWriteFailed,       ///< An output file could not be written.
    kEmptyImage,        ///< The input image has no pixels.
    kUnsupportedImage,  ///< The input image has an unsupported type or channel count.
    kInvalidParams,     ///< A parameter is out of range; the message says which one.
    kCaptureFailed,     ///< The camera did not deliver a picture.
    kNotSupported,      ///< The feature is not available in this build or platform.
    kOpenCvError,       ///< OpenCV threw an exception; the message holds its text.
};

/// @brief Return a short, stable name such as "file_not_found".
const char* to_string(Status status);

/// @brief Verbosity of the library. Higher levels include all lower ones.
///
/// Besides console messages, the detector uses the level to decide which debug images it
/// writes: kDebug saves the annotated result, kTrace also saves the mask and every evaluated
/// candidate. See DebugOptions in detector.hpp.
enum class LogLevel : std::uint8_t {
    kOff = 0,  ///< Print nothing, save nothing.
    kError,    ///< Failures only.
    kWarn,     ///< Failures and suspicious situations (default).
    kInfo,     ///< One summary line per image, like YOLO.
    kDebug,    ///< Every candidate with its scores and reject reason; saves the result image.
    kTrace,    ///< Raw measurements; also saves the mask and per-candidate images.
};

/// @brief Return the lower-case name of a level ("off", "error", ..., "trace").
const char* to_string(LogLevel level);

/// @brief Parse a level name (case-insensitive) or its number 0-5.
/// @return false when the text is not a level; @p level is then unchanged.
bool parse_log_level(const std::string& text, LogLevel& level);

/// @brief Receiver of log messages, for example to forward them to a ROS 2 logger.
using LogSink = std::function<void(LogLevel level, const std::string& message)>;

/// @brief Replace the global log sink. Passing an empty function restores the default sink,
/// which writes "[opencia] LEVEL: message" lines to stderr. Calls are serialized.
/// A callback may replace itself or log a nested message on the same thread. Avoid
/// unconditional recursive logging and waiting for other threads that need the sink.
void set_log_sink(LogSink sink);

/// @brief Send @p message to the sink when @p level is enabled by @p threshold.
void log(LogLevel threshold, LogLevel level, const std::string& message);

}  // namespace opencia
