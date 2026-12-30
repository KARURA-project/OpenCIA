#include "opencia/io.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <string>
#include <vector>

#include "internal.hpp"

#ifdef OPENCIA_HAVE_VIDEOIO
#include <opencv2/videoio.hpp>
#endif

#ifndef _WIN32
#include <unistd.h>
#endif

namespace opencia {

namespace fs = std::filesystem;

namespace {

// std::filesystem::u8path is deprecated in C++20; char8_t strings replace it there.
fs::path utf8_path(const std::string& text) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(text.begin(), text.end()));
#else
    return fs::u8path(text);
#endif
}

std::string path_to_utf8(const fs::path& path) {
#if defined(__cpp_char8_t)
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
#else
    return path.u8string();
#endif
}

std::string lower_extension(const std::string& path) {
    std::string extension = path_to_utf8(utf8_path(path).extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension;
}

int read_be16(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return (bytes[offset] << 8) | bytes[offset + 1];
}

#ifndef _WIN32
// Return the first of @p names that is an executable file on PATH, or "".
std::string find_executable(const std::vector<std::string>& names) {
    const char* path_variable = std::getenv("PATH");
    if (path_variable == nullptr) {
        return {};
    }
    const std::string paths = path_variable;
    for (const std::string& name : names) {
        std::size_t begin = 0;
        while (begin <= paths.size()) {
            const std::size_t end = std::min(paths.find(':', begin), paths.size());
            const std::string directory = paths.substr(begin, end - begin);
            const std::string candidate = (directory.empty() ? "." : directory) + "/" + name;
            if (::access(candidate.c_str(), X_OK) == 0) {
                return candidate;
            }
            begin = end + 1;
        }
    }
    return {};
}

// Quote one argument for /bin/sh so that spaces or quotes in a path cannot inject commands.
std::string shell_quote(const std::string& text) {
    std::string quoted = "'";
    for (const char c : text) {
        quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
    }
    return quoted + "'";
}

Status capture_with_rpicam(const std::string& executable, const std::string& path,
                           const CaptureOptions& options) {
    std::string command = shell_quote(executable) + " -n -t " +
                          std::to_string(std::max(1, options.timeout_ms)) + " -o " +
                          shell_quote(path);
    if (options.width > 0 && options.height > 0) {
        command += " --width " + std::to_string(options.width) + " --height " +
                   std::to_string(options.height);
    }
    command += " > /dev/null 2>&1";
    if (std::system(command.c_str()) != 0) {
        return Status::kCaptureFailed;
    }
    std::error_code error;
    return fs::exists(utf8_path(path), error) ? Status::kOk : Status::kCaptureFailed;
}
#endif

Status capture_with_opencv(const std::string& path, const CaptureOptions& options) {
#ifdef OPENCIA_HAVE_VIDEOIO
    cv::VideoCapture camera(options.camera_index);
    if (!camera.isOpened()) {
        return Status::kCaptureFailed;
    }
    if (options.width > 0 && options.height > 0) {
        camera.set(cv::CAP_PROP_FRAME_WIDTH, options.width);
        camera.set(cv::CAP_PROP_FRAME_HEIGHT, options.height);
    }
    cv::Mat frame;
    // The first frames of many webcams are dark until auto exposure settles.
    for (int i = 0; i < std::max(0, options.warmup_frames); ++i) {
        camera.read(frame);
    }
    if (!camera.read(frame) || frame.empty()) {
        return Status::kCaptureFailed;
    }
    return save_image(path, frame);
#else
    (void)path;
    (void)options;
    return Status::kNotSupported;
#endif
}

}  // namespace

namespace internal {

bool read_file(const std::string& path, std::vector<std::uint8_t>& bytes) {
    // Linux opens a directory like a file and then reports an absurd size for it.
    std::error_code error;
    if (fs::is_directory(utf8_path(path), error)) {
        return false;
    }
    std::ifstream stream(utf8_path(path), std::ios::binary | std::ios::ate);
    if (!stream) {
        return false;
    }
    const std::streamoff size = stream.tellg();
    if (size < 0) {
        return false;
    }
    bytes.resize(static_cast<std::size_t>(size));
    stream.seekg(0);
    return static_cast<bool>(
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)));
}

bool write_file(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(utf8_path(path), std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    stream.close();  // Flushes; a full disk is often noticed only here.
    return static_cast<bool>(stream);
}

bool is_jpeg(const std::vector<std::uint8_t>& bytes) {
    return bytes.size() > 3 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF;
}

cv::Size jpeg_frame_size(const std::vector<std::uint8_t>& bytes) {
    // Walk the marker segments up to the first start-of-frame (SOFn) header, which stores
    // the height and width. DHT (C4), JPG (C8) and DAC (CC) share the range but are not SOF.
    std::size_t offset = 2;
    while (offset + 4 <= bytes.size()) {
        if (bytes[offset] != 0xFF) {
            return {};
        }
        const std::uint8_t marker = bytes[offset + 1];
        if (marker == 0xFF) {  // Fill byte.
            ++offset;
            continue;
        }
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            offset += 2;  // Markers without a length field.
            continue;
        }
        const bool is_sof =
            marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
        if (is_sof) {
            if (offset + 9 > bytes.size()) {
                return {};
            }
            return {read_be16(bytes, offset + 7), read_be16(bytes, offset + 5)};
        }
        if (marker == 0xDA || marker == 0xD9) {  // Scan data or end of image.
            return {};
        }
        offset += 2 + static_cast<std::size_t>(read_be16(bytes, offset + 2));
    }
    return {};
}

cv::Size jpeg_original_size(const std::vector<std::uint8_t>& bytes, cv::Size decoded,
                            int reduction) {
    // libjpeg rounds reduced sizes up. EXIF orientation may have rotated the decoded image.
    const cv::Size header = jpeg_frame_size(bytes);
    const auto reduced = [reduction](int length) { return (length + reduction - 1) / reduction; };
    if (reduced(header.width) == decoded.width && reduced(header.height) == decoded.height) {
        return header;
    }
    if (reduced(header.height) == decoded.width && reduced(header.width) == decoded.height) {
        return {header.height, header.width};
    }
    return {decoded.width * reduction, decoded.height * reduction};
}

void split_path(const std::string& path, std::string& directory, std::string& stem) {
    const fs::path parsed = utf8_path(path);
    directory = path_to_utf8(parsed.parent_path());
    stem = path_to_utf8(parsed.stem());
    if (directory.empty()) {
        directory = ".";
    }
}

bool make_directories(const std::string& directory) {
    if (directory.empty()) {
        return true;
    }
    std::error_code error;
    fs::create_directories(utf8_path(directory), error);
    return fs::is_directory(utf8_path(directory), error);
}

std::string join_path(const std::string& directory, const std::string& name) {
    if (directory.empty()) {
        return name;
    }
    return path_to_utf8(utf8_path(directory) / utf8_path(name));
}

}  // namespace internal

Status load_image(const std::string& path, LoadedImage& out, int decode_reduction) {
    if (decode_reduction != 1 && decode_reduction != 2 && decode_reduction != 4 &&
        decode_reduction != 8) {
        return Status::kInvalidParams;
    }
    std::vector<std::uint8_t> bytes;
    if (!internal::read_file(path, bytes)) {
        return Status::kFileNotFound;
    }
    try {
        const bool jpeg = internal::is_jpeg(bytes);
        int flags = cv::IMREAD_COLOR;
        if (jpeg && decode_reduction == 2) {
            flags = cv::IMREAD_REDUCED_COLOR_2;
        } else if (jpeg && decode_reduction == 4) {
            flags = cv::IMREAD_REDUCED_COLOR_4;
        } else if (jpeg && decode_reduction == 8) {
            flags = cv::IMREAD_REDUCED_COLOR_8;
        }
        out.image = cv::imdecode(bytes, flags);
        if (out.image.empty()) {
            return Status::kDecodeFailed;
        }
        out.decode_reduction = decode_reduction;
        if (decode_reduction == 1) {
            out.original_size = out.image.size();
        } else if (jpeg) {
            out.original_size =
                internal::jpeg_original_size(bytes, out.image.size(), decode_reduction);
        } else {
            out.original_size = out.image.size();
            const cv::Size reduced((out.image.cols + decode_reduction - 1) / decode_reduction,
                                   (out.image.rows + decode_reduction - 1) / decode_reduction);
            cv::resize(out.image, out.image, reduced, 0.0, 0.0, cv::INTER_AREA);
        }
    } catch (const cv::Exception&) {
        // Corrupt files make some decoders throw instead of returning an empty image.
        return Status::kDecodeFailed;
    }
    return Status::kOk;
}

Status save_image(const std::string& path, const cv::Mat& image) {
    if (image.empty()) {
        return Status::kEmptyImage;
    }
    std::string extension = lower_extension(path);
    if (extension.empty()) {
        extension = ".png";
    }
    std::vector<std::uint8_t> bytes;
    try {
        if (!cv::imencode(extension, image, bytes)) {
            return Status::kWriteFailed;
        }
    } catch (const cv::Exception&) {
        // imencode throws for extensions without an encoder.
        return Status::kWriteFailed;
    }
    return internal::write_file(path, bytes) ? Status::kOk : Status::kWriteFailed;
}

Status capture_still(const std::string& path, const CaptureOptions& options) {
    if (options.width < 0 || options.height < 0 || (options.width == 0) != (options.height == 0)) {
        return Status::kInvalidParams;
    }
#ifndef _WIN32
    if (options.backend != CaptureBackend::kOpenCv) {
        const std::string executable =
            find_executable({"rpicam-jpeg", "rpicam-still", "libcamera-jpeg", "libcamera-still"});
        if (!executable.empty()) {
            return capture_with_rpicam(executable, path, options);
        }
        if (options.backend == CaptureBackend::kRpicam) {
            return Status::kNotSupported;
        }
    }
#else
    if (options.backend == CaptureBackend::kRpicam) {
        return Status::kNotSupported;
    }
#endif
    try {
        return capture_with_opencv(path, options);
    } catch (const cv::Exception&) {
        return Status::kCaptureFailed;
    }
}

}  // namespace opencia
