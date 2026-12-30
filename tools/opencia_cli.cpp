// opencia_cli: command-line front end of openCIA (detect, tune, pick, hu, capture, ...).
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <opencv2/core.hpp>
#include <regex>
#include <string>
#include <vector>

#include "opencia/opencia.hpp"

#ifdef OPENCIA_HAVE_GUI
#include "opencia/gui.hpp"
#endif

namespace {

namespace fs = std::filesystem;

constexpr int kExitOk = 0;
constexpr int kExitFailure = 1;
constexpr int kExitUsage = 2;

const char* const kUsage = R"(openCIA command-line tool

Usage: opencia_cli <command> [arguments] [options]

Commands:
  detect <image|dir>...  Detect objects and print YOLO-style results.
  tune <image>           Trackbar tuner for HSV, score and area (GUI).
  pick <image>           Click pixels to collect an HSV range (GUI).
  hu <image>             Print the Hu moments of the largest blob (for --shape template).
  brightness <image>     Print the mean brightness (HSV value, 0-255).
  capture <out.jpg>      Take a picture (rpicam on a Raspberry Pi, OpenCV elsewhere).
  bench <image>          Time every stage of the detector.
  config <out.yaml>      Write the parameters (defaults + options) to a file.
  version                Print versions and build features.

Detector options:
  --config FILE          Load parameters (YAML, JSON or XML); options below override it.
  --shape NAME           any, circle, ellipse, triangle, rectangle, polygon, cone, template.
                         Resets the shape thresholds to that shape's defaults.
  --color SPEC           Preset (red, orange, yellow, green, blue, white) or
                         H_MIN,H_MAX,S_MIN,S_MAX,V_MIN,V_MAX. Repeat for a union.
  --scale S              Processing scale, 0 < S <= 1 (0.5 processes about a quarter of the pixels).
  --min-score X          Lowest accepted score, 0-1.
  --min-area PX          Smallest blob in original pixels.
  --large-area PX        Accept blobs this large without a shape test (0 = off).
  --max-results N        Number of detections to return.
  --vertices N           Corners for --shape polygon.
  --open PX / --close PX Morphological opening / closing kernel in original pixels.
  --log-level LEVEL      off, error, warn, info, debug (saves annotated image), trace.
  --debug-dir DIR        Folder for debug images (default: next to the input file).

Output options:
  --save                 detect: save "<stem>_opencia.jpg" next to each input (YOLO save=True).
  --save-dir DIR         detect: save annotated images into DIR instead.
  --show                 detect: show each annotated image, any key for the next (GUI).
  --rejected             detect: also print and draw rejected candidates.
  --json                 detect: print one JSON object per image instead of text.
  --out FILE             tune, pick: write the resulting parameters to FILE.
  --runs N               bench: 1 to 1000000 runs (default 20).
  --reduction N          brightness: JPEG decode reduction 1, 2, 4 or 8 (default 1).
  --width W --height H   capture: specify both positive dimensions or omit both.
                         --backend auto|rpicam|opencv  --camera N
)";

struct Options {
    std::vector<std::string> positional;
    std::map<std::string, std::vector<std::string>> values;  // --key value (repeatable).
    std::vector<std::string> flags;                          // --key without value.

    bool has(const std::string& key) const {
        return values.count(key) > 0 || std::find(flags.begin(), flags.end(), key) != flags.end();
    }
    std::string value(const std::string& key, const std::string& fallback = {}) const {
        const auto it = values.find(key);
        return it == values.end() ? fallback : it->second.back();
    }
};

const std::vector<std::string> kFlagOptions = {"--save", "--show", "--rejected", "--json",
                                               "--help"};

bool accepts_option(const std::string& command, const std::string& key) {
    static const std::map<std::string, std::vector<std::string>> specific = {
        {"detect", {"--save", "--save-dir", "--show", "--rejected", "--json"}},
        {"pick", {"--out"}},
        {"tune", {"--out"}},
        {"bench", {"--runs"}},
        {"brightness", {"--reduction"}},
        {"capture", {"--width", "--height", "--backend", "--camera"}}};
    static const std::vector<std::string> detector = {
        "--config",   "--shape",      "--color",       "--scale",    "--min-score",
        "--min-area", "--large-area", "--max-results", "--vertices", "--open",
        "--close",    "--log-level",  "--debug-dir"};
    if (key == "--help")
        return true;
    const auto it = specific.find(command);
    if (it != specific.end() &&
        std::find(it->second.begin(), it->second.end(), key) != it->second.end()) {
        return true;
    }
    if (command == "hu" &&
        (key == "--shape" || key == "--vertices" || key == "--min-score" || key == "--max-results"))
        return false;
    return (command == "detect" || command == "bench" || command == "config" || command == "hu" ||
            command == "tune" || command == "pick") &&
           std::find(detector.begin(), detector.end(), key) != detector.end();
}

bool parse_arguments(int argc, const char* const* argv, Options& options, std::string& error) {
    for (int i = 2; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument.rfind("--", 0) != 0) {
            options.positional.push_back(argument);
        } else if (!accepts_option(argv[1], argument)) {
            error = "unsupported option for " + std::string(argv[1]) + ": " + argument;
            return false;
        } else if (std::find(kFlagOptions.begin(), kFlagOptions.end(), argument) !=
                   kFlagOptions.end()) {
            options.flags.push_back(argument);
        } else if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) {
            options.values[argument].push_back(argv[++i]);
        } else {
            error = "missing value for " + argument;
            return false;
        }
    }
    return true;
}

bool parse_number(const std::string& text, double& value) {
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return std::isfinite(value) && end != text.c_str() && *end == '\0';
}

bool parse_int(const std::string& text, int& value) {
    double number = 0.0;
    if (!parse_number(text, number) || number < std::numeric_limits<int>::min() ||
        number > std::numeric_limits<int>::max() || std::trunc(number) != number) {
        return false;
    }
    value = static_cast<int>(number);
    return true;
}

bool parse_color(const std::string& text, opencia::HsvRange& range) {
    if (opencia::presets::find(text, range)) {
        return true;
    }
    std::vector<int> numbers;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = std::min(text.find(',', begin), text.size());
        int number = 0;
        if (!parse_int(text.substr(begin, end - begin), number)) {
            return false;
        }
        numbers.push_back(number);
        begin = end + 1;
    }
    if (numbers.size() != 6) {
        return false;
    }
    range = {numbers[0], numbers[1], numbers[2], numbers[3], numbers[4], numbers[5]};
    return range.is_valid();
}

// Build detector parameters from --config and the override options.
bool build_params(const Options& options, opencia::DetectorParams& params, std::string& error) {
    params.debug.log_level = opencia::LogLevel::kWarn;
    if (options.has("--config")) {
        if (opencia::load_params(options.value("--config"), params, &error) !=
            opencia::Status::kOk) {
            return false;
        }
    }
    if (options.has("--shape")) {
        opencia::Shape shape = opencia::Shape::kAny;
        if (!opencia::parse_shape(options.value("--shape"), shape)) {
            error = "unknown shape '" + options.value("--shape") + "'";
            return false;
        }
        std::vector<double> hu = params.shape.template_hu_moments;
        params.shape = opencia::ShapeParams::defaults_for(shape);
        params.shape.template_hu_moments = hu;
    }
    if (options.values.count("--color") > 0) {
        params.color.ranges.clear();
        for (const std::string& spec : options.values.at("--color")) {
            opencia::HsvRange range;
            if (!parse_color(spec, range)) {
                error = "bad --color '" + spec + "' (preset name or six numbers)";
                return false;
            }
            params.color.ranges.push_back(range);
        }
    }
    const struct {
        const char* key;
        double* target;
    } real_options[] = {
        {"--scale", &params.processing_scale},
        {"--min-score", &params.shape.min_score},
        {"--min-area", &params.min_area_px},
        {"--large-area", &params.large_area_px},
    };
    for (const auto& option : real_options) {
        if (options.has(option.key) && !parse_number(options.value(option.key), *option.target)) {
            error = std::string("bad number for ") + option.key;
            return false;
        }
    }
    const struct {
        const char* key;
        int* target;
    } int_options[] = {
        {"--max-results", &params.max_results},
        {"--vertices", &params.shape.polygon_vertices},
        {"--open", &params.color.open_kernel_px},
        {"--close", &params.color.close_kernel_px},
    };
    for (const auto& option : int_options) {
        if (options.has(option.key) && !parse_int(options.value(option.key), *option.target)) {
            error = std::string("bad integer for ") + option.key;
            return false;
        }
    }
    if (options.has("--log-level") &&
        !opencia::parse_log_level(options.value("--log-level"), params.debug.log_level)) {
        error = "unknown log level '" + options.value("--log-level") + "'";
        return false;
    }
    if (options.has("--debug-dir")) {
        params.debug.output_dir = options.value("--debug-dir");
    }
    error = params.validate();
    return error.empty();
}

bool is_image_file(const fs::path& path) {
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::vector<std::string> kExtensions = {".jpg", ".jpeg", ".png", ".bmp",
                                                         ".tif", ".tiff", ".webp"};
    return std::find(kExtensions.begin(), kExtensions.end(), extension) != kExtensions.end();
}

// Names written by --save and by the debug and trace log levels: <stem>_opencia.jpg,
// <stem>_mask.png and <stem>_cand<label>_<reason>.png. Matching the complete ending keeps
// pictures such as "birthday_candle.jpg".
bool is_generated_file(const std::string& name) {
    static const std::regex pattern("_opencia\\.jpg$|_mask\\.png$|_cand[0-9]+_[a-z_]+\\.png$");
    return std::regex_search(name, pattern);
}

// Expand directories into the image files they contain (sorted, not recursive), skipping
// annotated outputs of earlier runs.
std::vector<std::string> expand_inputs(const std::vector<std::string>& inputs) {
    std::vector<std::string> files;
    for (const std::string& input : inputs) {
        std::error_code error;
        if (!fs::is_directory(input, error)) {
            files.push_back(input);
            continue;
        }
        std::vector<std::string> found;
        for (const auto& entry : fs::directory_iterator(input, error)) {
            const std::string name = entry.path().filename().string();
            if (entry.is_regular_file() && is_image_file(entry.path()) &&
                !is_generated_file(name)) {
                found.push_back(entry.path().string());
            }
        }
        std::sort(found.begin(), found.end());
        files.insert(files.end(), found.begin(), found.end());
    }
    return files;
}

std::string json_escape(const std::string& text) {
    std::string escaped;
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            escaped += '\\';
            escaped += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char buffer[8];
            std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
            escaped += buffer;
        } else {
            escaped += c;
        }
    }
    return escaped;
}

void print_json_detection(const opencia::Detection& d) {
    std::printf(
        "{\"kind\":\"%s\",\"shape\":\"%s\",\"accepted\":%s,\"reason\":\"%s\","
        "\"score\":%.4f,\"centroid\":[%.2f,%.2f],\"offset\":[%.2f,%.2f],"
        "\"box\":[%.1f,%.1f,%.1f,%.1f],\"area\":%.1f,\"aspect_ratio\":%.3f}",
        opencia::to_string(d.kind), opencia::to_string(d.shape), d.accepted() ? "true" : "false",
        opencia::to_string(d.reject_reason), d.score, d.centroid_px.x, d.centroid_px.y,
        d.offset_px.x, d.offset_px.y, d.bounding_box_px.x, d.bounding_box_px.y,
        d.bounding_box_px.width, d.bounding_box_px.height, d.area_px, d.aspect_ratio);
}

void print_json(const opencia::DetectionResult& result, bool with_rejected) {
    std::printf(
        "{\"source\":\"%s\",\"status\":\"%s\",\"width\":%d,\"height\":%d,"
        "\"time_ms\":%.2f,\"detections\":[",
        json_escape(result.source).c_str(), opencia::to_string(result.status),
        result.image_size.width, result.image_size.height, result.timing.total_ms);
    for (std::size_t i = 0; i < result.detections.size(); ++i) {
        std::printf(i == 0 ? "" : ",");
        print_json_detection(result.detections[i]);
    }
    std::printf("]");
    if (with_rejected) {
        std::printf(",\"rejected\":[");
        for (std::size_t i = 0; i < result.rejected.size(); ++i) {
            std::printf(i == 0 ? "" : ",");
            print_json_detection(result.rejected[i]);
        }
        std::printf("]");
    }
    std::printf("}\n");
}

void print_text(const opencia::DetectionResult& result, bool with_rejected) {
    if (!result.ok()) {
        std::printf("%s: %s: %s\n", result.source.c_str(), opencia::to_string(result.status),
                    result.message.c_str());
        return;
    }
    std::printf("%s: %dx%d %zu detection(s), %.1f ms\n", result.source.c_str(),
                result.image_size.width, result.image_size.height, result.detections.size(),
                result.timing.total_ms);
    const auto print_one = [](const opencia::Detection& d, int rank) {
        std::printf("  %s box=(%.0f, %.0f, %.0f, %.0f) area=%.0f offset=(%+.1f, %+.1f)\n",
                    opencia::format_label(d, rank).c_str(), d.bounding_box_px.x,
                    d.bounding_box_px.y, d.bounding_box_px.width, d.bounding_box_px.height,
                    d.area_px, d.offset_px.x, d.offset_px.y);
    };
    for (std::size_t i = 0; i < result.detections.size(); ++i) {
        print_one(result.detections[i], static_cast<int>(i) + 1);
    }
    if (with_rejected) {
        for (const opencia::Detection& rejected : result.rejected) {
            print_one(rejected, 0);
        }
    }
}

int command_detect(const Options& options) {
    opencia::DetectorParams params;
    std::string error;
    if (!build_params(options, params, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return kExitUsage;
    }
    const std::vector<std::string> files = expand_inputs(options.positional);
    if (files.empty()) {
        std::fprintf(stderr, "error: detect needs at least one image or directory\n");
        return kExitUsage;
    }
#ifndef OPENCIA_HAVE_GUI
    if (options.has("--show")) {
        std::fprintf(stderr, "error: --show needs a build with OpenCV highgui\n");
        return kExitUsage;
    }
#endif
    const bool save = options.has("--save") || options.has("--save-dir");
    const bool with_rejected = options.has("--rejected");
    opencia::DrawOptions draw;
    draw.draw_rejected = with_rejected;
    opencia::Detector detector(params);
    int status = kExitOk;
    for (const std::string& file : files) {
        const opencia::DetectionResult result = detector.detect_file(file);
        if (options.has("--json")) {
            print_json(result, with_rejected);
        } else {
            print_text(result, with_rejected);
        }
        if (!result.ok()) {
            status = kExitFailure;
            continue;
        }
        if (!save && !options.has("--show")) {
            continue;
        }
        // Draw on the full-resolution picture so that the saved image matches the input.
        opencia::LoadedImage loaded;
        if (opencia::load_image(file, loaded) != opencia::Status::kOk) {
            continue;
        }
        const cv::Mat annotated = opencia::annotate(loaded.image, result, draw);
        if (save) {
            const fs::path input(file);
            const fs::path directory = options.has("--save-dir")
                                           ? fs::path(options.value("--save-dir"))
                                           : input.parent_path();
            std::error_code ignored;
            fs::create_directories(directory, ignored);
            const fs::path output = directory / (input.stem().string() + "_opencia.jpg");
            if (opencia::save_image(output.string(), annotated) == opencia::Status::kOk) {
                std::fprintf(stderr, "saved %s\n", output.string().c_str());
            } else {
                std::fprintf(stderr, "cannot write %s\n", output.string().c_str());
                status = kExitFailure;
            }
        }
#ifdef OPENCIA_HAVE_GUI
        if (options.has("--show")) {
            const int key = opencia::show_detections(loaded.image, result, "openCIA", 0);
            if ((key & 0xFF) == 27 || (key & 0xFF) == 'q') {
                break;
            }
        }
#endif
    }
    return status;
}

int command_hu(const Options& options) {
    opencia::DetectorParams params;
    std::string error;
    if (!build_params(options, params, error) || options.positional.size() != 1) {
        std::fprintf(stderr, "error: %s\n", error.empty() ? "hu needs one image" : error.c_str());
        return kExitUsage;
    }
    // Color only: the largest blob is the reference shape.
    params.shape = opencia::ShapeParams::defaults_for(opencia::Shape::kAny);
    params.rank_by = opencia::RankBy::kArea;
    params.max_results = 1;
    const opencia::DetectionResult result = opencia::detect_file(options.positional[0], params);
    if (!result.ok() || result.detections.empty()) {
        std::fprintf(stderr, "error: %s\n",
                     result.ok() ? "no blob of the selected color" : result.message.c_str());
        return kExitFailure;
    }
    const opencia::Detection& blob = result.detections.front();
    std::printf("# Largest blob: area %.0f px at (%.0f, %.0f). Paste into the shape section:\n",
                blob.area_px, blob.centroid_px.x, blob.centroid_px.y);
    std::printf("type: template\ntemplate_hu_moments: [");
    for (std::size_t i = 0; i < blob.hu_moments.size(); ++i) {
        std::printf("%s%.10e", i == 0 ? " " : ", ", blob.hu_moments[i]);
    }
    std::printf(" ]\n");
    return kExitOk;
}

int command_brightness(const Options& options) {
    int reduction = 1;
    if (options.positional.size() != 1 ||
        (options.has("--reduction") && !parse_int(options.value("--reduction"), reduction))) {
        std::fprintf(stderr, "error: brightness needs one image and an optional --reduction\n");
        return kExitUsage;
    }
    opencia::LoadedImage loaded;
    const opencia::Status status = opencia::load_image(options.positional[0], loaded, reduction);
    if (status != opencia::Status::kOk) {
        std::fprintf(stderr, "error: %s\n", opencia::to_string(status));
        return kExitFailure;
    }
    std::printf("%.2f\n", opencia::mean_brightness(loaded.image));
    return kExitOk;
}

int command_capture(const Options& options) {
    opencia::CaptureOptions capture;
    const std::string backend = options.value("--backend", "auto");
    if (backend == "rpicam") {
        capture.backend = opencia::CaptureBackend::kRpicam;
    } else if (backend == "opencv") {
        capture.backend = opencia::CaptureBackend::kOpenCv;
    } else if (backend != "auto") {
        std::fprintf(stderr, "error: --backend must be auto, rpicam or opencv\n");
        return kExitUsage;
    }
    if (options.positional.size() != 1) {
        std::fprintf(stderr, "error: capture needs one output path\n");
        return kExitUsage;
    }
    if ((options.has("--width") || options.has("--height")) &&
        (!parse_int(options.value("--width"), capture.width) ||
         !parse_int(options.value("--height"), capture.height) || capture.width <= 0 ||
         capture.height <= 0)) {
        std::fprintf(stderr, "error: specify both --width and --height as positive integers\n");
        return kExitUsage;
    }
    if (options.has("--camera") && !parse_int(options.value("--camera"), capture.camera_index)) {
        std::fprintf(stderr, "error: --camera needs an integer\n");
        return kExitUsage;
    }
    const opencia::Status status = opencia::capture_still(options.positional[0], capture);
    std::printf("%s\n", opencia::to_string(status));
    return status == opencia::Status::kOk ? kExitOk : kExitFailure;
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values.empty() ? 0.0 : values[values.size() / 2];
}

int command_bench(const Options& options) {
    opencia::DetectorParams params;
    std::string error;
    int runs = 20;
    if (!build_params(options, params, error) || options.positional.size() != 1) {
        std::fprintf(stderr, "error: %s\n",
                     error.empty() ? "bench needs one image" : error.c_str());
        return kExitUsage;
    }
    if (options.has("--runs") &&
        (!parse_int(options.value("--runs"), runs) || runs < 1 || runs > 1000000)) {
        std::fprintf(stderr, "error: --runs must be an integer from 1 to 1000000\n");
        return kExitUsage;
    }
    params.debug.log_level = opencia::LogLevel::kOff;
    opencia::Detector detector(params);
    std::vector<double> decode;
    std::vector<double> color;
    std::vector<double> components;
    std::vector<double> shapes;
    std::vector<double> total;
    std::size_t detections = 0;
    for (int i = -1; i < runs; ++i) {
        const opencia::DetectionResult result = detector.detect_file(options.positional[0]);
        if (!result.ok()) {
            std::fprintf(stderr, "error: %s\n", result.message.c_str());
            return kExitFailure;
        }
        if (i < 0) {
            continue;  // Warm-up: first-touch allocation and OpenCV thread pool start.
        }
        decode.push_back(result.timing.decode_ms);
        color.push_back(result.timing.color_ms);
        components.push_back(result.timing.components_ms);
        shapes.push_back(result.timing.shapes_ms);
        total.push_back(result.timing.total_ms);
        detections = result.detections.size();
    }
    std::printf("%s: %d runs, scale %.3f, %zu detection(s), %d OpenCV threads\n",
                options.positional[0].c_str(), runs, params.processing_scale, detections,
                cv::getNumThreads());
    std::printf("  median ms: decode %.2f, color %.2f, components %.2f, shapes %.2f, total %.2f\n",
                median(decode), median(color), median(components), median(shapes), median(total));
    std::printf("  min total %.2f ms, max total %.2f ms\n",
                *std::min_element(total.begin(), total.end()),
                *std::max_element(total.begin(), total.end()));
    return kExitOk;
}

int command_config(const Options& options) {
    opencia::DetectorParams params;
    std::string error;
    if (!build_params(options, params, error) || options.positional.size() != 1) {
        std::fprintf(stderr, "error: %s\n",
                     error.empty() ? "config needs one output file" : error.c_str());
        return kExitUsage;
    }
    const opencia::Status status = opencia::save_params(options.positional[0], params);
    std::printf("%s %s\n", status == opencia::Status::kOk ? "wrote" : "cannot write",
                options.positional[0].c_str());
    return status == opencia::Status::kOk ? kExitOk : kExitFailure;
}

#ifdef OPENCIA_HAVE_GUI
int command_gui(const std::string& command, const Options& options) {
    opencia::DetectorParams params;
    std::string error;
    if (!build_params(options, params, error) || options.positional.size() != 1) {
        std::fprintf(stderr, "error: %s\n", error.empty() ? "needs one image" : error.c_str());
        return kExitUsage;
    }
    opencia::LoadedImage loaded;
    const opencia::Status status = opencia::load_image(options.positional[0], loaded);
    if (status != opencia::Status::kOk) {
        std::fprintf(stderr, "error: %s\n", opencia::to_string(status));
        return kExitFailure;
    }
    if (command == "pick") {
        params.color.ranges = {opencia::run_hsv_picker(loaded.image)};
    } else {
        const fs::path input(options.positional[0]);
        const std::string stem = (input.parent_path() / input.stem()).string();
        params = opencia::run_detection_tuner(loaded.image, params, stem);
    }
    if (options.has("--out")) {
        const opencia::Status saved = opencia::save_params(options.value("--out"), params);
        std::printf("%s %s\n", saved == opencia::Status::kOk ? "wrote" : "cannot write",
                    options.value("--out").c_str());
    }
    return kExitOk;
}
#endif

int command_version() {
    std::printf("openCIA %s, OpenCV %s\n", opencia::kVersionString, CV_VERSION);
#ifdef OPENCIA_HAVE_GUI
    std::printf("GUI tools: yes\n");
#else
    std::printf("GUI tools: no (OpenCV highgui not found at build time)\n");
#endif
    return kExitOk;
}

}  // namespace

static int run_cli(int argc, const char* const* argv) {
    if (argc < 2) {
        std::fputs(kUsage, stderr);
        return kExitUsage;
    }
    const std::string command = argv[1];
    Options options;
    std::string error;
    if (command == "-h" || command == "--help" || command == "help") {
        std::fputs(kUsage, stdout);
        return kExitOk;
    }
    if (!parse_arguments(argc, argv, options, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return kExitUsage;
    }
    if (options.has("--help")) {
        std::fputs(kUsage, stdout);
        return kExitOk;
    }
    if (command == "detect") {
        return command_detect(options);
    }
    if (command == "hu") {
        return command_hu(options);
    }
    if (command == "brightness") {
        return command_brightness(options);
    }
    if (command == "capture") {
        return command_capture(options);
    }
    if (command == "bench") {
        return command_bench(options);
    }
    if (command == "config") {
        return command_config(options);
    }
    if (command == "version") {
        return command_version();
    }
    if (command == "tune" || command == "pick") {
#ifdef OPENCIA_HAVE_GUI
        return command_gui(command, options);
#else
        std::fprintf(stderr, "error: %s needs a build with OpenCV highgui\n", command.c_str());
        return kExitFailure;
#endif
    }
    std::fprintf(stderr, "error: unknown command '%s'\n\n%s", command.c_str(), kUsage);
    return kExitUsage;
}

#ifdef OPENCIA_CARGO
extern "C" int opencia_main(int argc, const char* const* argv) noexcept {
#else
int main(int argc, char** argv) {
#endif
    try {
        return run_cli(argc, argv);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
    } catch (...) {
        std::fputs("error: unexpected failure\n", stderr);
    }
    return kExitFailure;
}
