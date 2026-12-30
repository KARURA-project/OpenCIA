#include "opencia/common.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <memory>
#include <mutex>
#include <utility>

namespace opencia {

namespace {

std::recursive_mutex& sink_mutex() {
    static std::recursive_mutex mutex;
    return mutex;
}

std::shared_ptr<LogSink>& sink_storage() {
    static std::shared_ptr<LogSink> sink;
    return sink;
}

std::string to_lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

}  // namespace

const char* to_string(Status status) {
    switch (status) {
        case Status::kOk:
            return "ok";
        case Status::kFileNotFound:
            return "file_not_found";
        case Status::kDecodeFailed:
            return "decode_failed";
        case Status::kWriteFailed:
            return "write_failed";
        case Status::kEmptyImage:
            return "empty_image";
        case Status::kUnsupportedImage:
            return "unsupported_image";
        case Status::kInvalidParams:
            return "invalid_params";
        case Status::kCaptureFailed:
            return "capture_failed";
        case Status::kNotSupported:
            return "not_supported";
        case Status::kOpenCvError:
            return "opencv_error";
    }
    return "unknown";
}

const char* to_string(LogLevel level) {
    switch (level) {
        case LogLevel::kOff:
            return "off";
        case LogLevel::kError:
            return "error";
        case LogLevel::kWarn:
            return "warn";
        case LogLevel::kInfo:
            return "info";
        case LogLevel::kDebug:
            return "debug";
        case LogLevel::kTrace:
            return "trace";
    }
    return "unknown";
}

bool parse_log_level(const std::string& text, LogLevel& level) {
    static const std::pair<const char*, LogLevel> kNames[] = {
        {"off", LogLevel::kOff},     {"0", LogLevel::kOff},     {"error", LogLevel::kError},
        {"1", LogLevel::kError},     {"warn", LogLevel::kWarn}, {"warning", LogLevel::kWarn},
        {"2", LogLevel::kWarn},      {"info", LogLevel::kInfo}, {"3", LogLevel::kInfo},
        {"debug", LogLevel::kDebug}, {"4", LogLevel::kDebug},   {"trace", LogLevel::kTrace},
        {"5", LogLevel::kTrace},
    };
    const std::string key = to_lower(text);
    for (const auto& [name, value] : kNames) {
        if (key == name) {
            level = value;
            return true;
        }
    }
    return false;
}

void set_log_sink(LogSink sink) {
    auto next = sink ? std::make_shared<LogSink>(std::move(sink)) : nullptr;
    const std::lock_guard<std::recursive_mutex> lock(sink_mutex());
    sink_storage().swap(next);
}

void log(LogLevel threshold, LogLevel level, const std::string& message) {
    if (level == LogLevel::kOff || level > threshold) {
        return;
    }
    const std::lock_guard<std::recursive_mutex> lock(sink_mutex());
    // Serialize calls as before, but allow the current thread to log or replace the sink.
    // Retain the same callable (including mutable state) until this invocation returns.
    if (const auto sink = sink_storage()) {
        (*sink)(level, message);
        return;
    }
    std::string name = to_string(level);
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    std::cerr << "[opencia] " << name << ": " << message << '\n';
}

}  // namespace opencia
