// DetectorParams <-> YAML / JSON / XML through cv::FileStorage (no extra dependency).
#include <algorithm>
#include <cctype>
#include <opencv2/core.hpp>
#include <string>
#include <vector>

#include "internal.hpp"
#include "opencia/io.hpp"

namespace opencia {

namespace {

const char* to_string(RankBy rank_by) {
    return rank_by == RankBy::kArea ? "area" : "score";
}

const char* to_string(HuDistanceMethod method) {
    switch (method) {
        case HuDistanceMethod::kI1:
            return "i1";
        case HuDistanceMethod::kI2:
            return "i2";
        case HuDistanceMethod::kI3:
            return "i3";
    }
    return "i1";
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool present(const cv::FileNode& node) {
    return !node.empty() && !node.isNone();
}

// Keys that are absent keep the value they already have.
template <typename T>
void read_value(const cv::FileNode& parent, const char* key, T& value) {
    const cv::FileNode node = parent[key];
    if (present(node)) {
        node >> value;
    }
}

std::string read_text(const cv::FileNode& parent, const char* key) {
    const cv::FileNode node = parent[key];
    return present(node) && node.isString() ? static_cast<std::string>(node) : std::string();
}

// OpenCV 4 writes the non-standard directive "%YAML:1.0" and refuses YAML text without
// it; OpenCV 5 writes "%YAML 1.2", which OpenCV 4 cannot read. Files are therefore saved
// without any directive (standard YAML that yamllint, Python and ROS tools also read) and
// "%YAML:1.0", which both versions accept, is put in front before parsing.
std::string strip_yaml_directive(const std::string& text) {
    const std::size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos || text.compare(start, 5, "%YAML") != 0) {
        return text;
    }
    const std::size_t line_end = text.find('\n', start);
    return line_end == std::string::npos ? std::string() : text.substr(line_end + 1);
}

std::string with_opencv_directive(const std::string& text) {
    const std::string body = strip_yaml_directive(text);
    const std::size_t start = body.find_first_not_of(" \t\r\n");
    if (start == std::string::npos || body[start] == '<' || body[start] == '{') {
        return text;  // Empty, XML or JSON.
    }
    return std::string("%YAML:1.0\n") + (body.compare(start, 3, "---") == 0 ? "" : "---\n") + body;
}

int format_flag(const std::string& path) {
    std::string extension;
    const std::size_t dot = path.find_last_of('.');
    if (dot != std::string::npos) {
        extension = lower(path.substr(dot));
    }
    if (extension == ".json") {
        return cv::FileStorage::FORMAT_JSON;
    }
    if (extension == ".xml") {
        return cv::FileStorage::FORMAT_XML;
    }
    return cv::FileStorage::FORMAT_YAML;
}

void write_range(cv::FileStorage& storage, const HsvRange& range) {
    storage << "{:" << "h_min" << range.h_min << "h_max" << range.h_max << "s_min" << range.s_min
            << "s_max" << range.s_max << "v_min" << range.v_min << "v_max" << range.v_max << "}";
}

bool read_shape(const cv::FileNode& node, ShapeParams& shape, std::string& error) {
    const std::string type_text = read_text(node, "type");
    if (!type_text.empty()) {
        Shape type = Shape::kEllipse;
        if (!parse_shape(type_text, type)) {
            error = "unknown shape.type '" + type_text + "'";
            return false;
        }
        // Start from the defaults of the new shape; keys in the file override them.
        shape = ShapeParams::defaults_for(type);
    }
    read_value(node, "min_score", shape.min_score);
    read_value(node, "min_aspect_ratio", shape.min_aspect_ratio);
    read_value(node, "max_aspect_ratio", shape.max_aspect_ratio);
    read_value(node, "min_angle_deg", shape.min_angle_deg);
    read_value(node, "max_angle_deg", shape.max_angle_deg);
    read_value(node, "max_tilt_deg", shape.max_tilt_deg);
    int merge = shape.merge_stacked_blobs ? 1 : 0;
    read_value(node, "merge_stacked_blobs", merge);
    shape.merge_stacked_blobs = merge != 0;
    read_value(node, "max_stack_gap", shape.max_stack_gap);
    read_value(node, "polygon_vertices", shape.polygon_vertices);
    const std::string method = lower(read_text(node, "hu_method"));
    if (method == "i1") {
        shape.hu_method = HuDistanceMethod::kI1;
    } else if (method == "i2") {
        shape.hu_method = HuDistanceMethod::kI2;
    } else if (method == "i3") {
        shape.hu_method = HuDistanceMethod::kI3;
    } else if (!method.empty()) {
        error = "unknown shape.hu_method '" + method + "' (use i1, i2 or i3)";
        return false;
    }
    const cv::FileNode moments = node["template_hu_moments"];
    if (present(moments)) {
        shape.template_hu_moments.clear();
        for (const cv::FileNode& value : moments) {
            shape.template_hu_moments.push_back(static_cast<double>(value));
        }
    }
    return true;
}

bool read_params(const cv::FileNode& root, DetectorParams& params, std::string& error) {
    read_value(root, "processing_scale", params.processing_scale);
    read_value(root, "min_area_px", params.min_area_px);
    read_value(root, "large_area_px", params.large_area_px);
    read_value(root, "max_candidates", params.max_candidates);
    read_value(root, "max_results", params.max_results);
    read_value(root, "max_box_overlap", params.max_box_overlap);
    const std::string rank_by = lower(read_text(root, "rank_by"));
    if (rank_by == "area") {
        params.rank_by = RankBy::kArea;
    } else if (rank_by == "score") {
        params.rank_by = RankBy::kScore;
    } else if (!rank_by.empty()) {
        error = "unknown rank_by '" + rank_by + "' (use score or area)";
        return false;
    }

    const cv::FileNode color = root["color"];
    if (present(color)) {
        const cv::FileNode ranges = color["ranges"];
        if (present(ranges)) {
            params.color.ranges.clear();
            for (const cv::FileNode& node : ranges) {
                HsvRange range;
                const std::string preset = read_text(node, "preset");
                if (!preset.empty() && !presets::find(preset, range)) {
                    error = "unknown color preset '" + preset + "'";
                    return false;
                }
                read_value(node, "h_min", range.h_min);
                read_value(node, "h_max", range.h_max);
                read_value(node, "s_min", range.s_min);
                read_value(node, "s_max", range.s_max);
                read_value(node, "v_min", range.v_min);
                read_value(node, "v_max", range.v_max);
                params.color.ranges.push_back(range);
            }
        }
        read_value(color, "open_kernel_px", params.color.open_kernel_px);
        read_value(color, "close_kernel_px", params.color.close_kernel_px);
    }

    const cv::FileNode shape = root["shape"];
    if (present(shape) && !read_shape(shape, params.shape, error)) {
        return false;
    }

    const cv::FileNode debug = root["debug"];
    if (present(debug)) {
        const std::string level = read_text(debug, "log_level");
        if (!level.empty() && !parse_log_level(level, params.debug.log_level)) {
            error = "unknown debug.log_level '" + level + "'";
            return false;
        }
        read_value(debug, "output_dir", params.debug.output_dir);
    }
    return true;
}

}  // namespace

Status load_params(const std::string& path, DetectorParams& params, std::string* error) {
    std::string message;
    Status status = Status::kOk;
    std::vector<std::uint8_t> bytes;
    if (!internal::read_file(path, bytes)) {
        status = Status::kFileNotFound;
        message = "cannot open " + path;
    } else {
        // Parse from memory: cv::FileStorage cannot open non-ASCII paths on Windows.
        DetectorParams loaded = params;
        try {
            const std::string text = with_opencv_directive(std::string(bytes.begin(), bytes.end()));
            cv::FileStorage storage(text, cv::FileStorage::READ | cv::FileStorage::MEMORY);
            if (!storage.isOpened()) {
                status = Status::kDecodeFailed;
                message = "not a YAML, JSON or XML file: " + path;
            } else {
                if (read_params(storage.root(), loaded, message)) {
                    message = loaded.validate();
                }
                status = message.empty() ? Status::kOk : Status::kInvalidParams;
            }
        } catch (const cv::Exception& exception) {
            status = Status::kDecodeFailed;
            message = exception.what();
        }
        if (status == Status::kOk) {
            params = loaded;
        }
    }
    if (error != nullptr) {
        *error = message;
    }
    return status;
}

Status save_params(const std::string& path, const DetectorParams& params) {
    std::string text;
    try {
        cv::FileStorage storage(
            std::string(), cv::FileStorage::WRITE | cv::FileStorage::MEMORY | format_flag(path));
        storage << "processing_scale" << params.processing_scale;
        storage << "min_area_px" << params.min_area_px;
        storage << "large_area_px" << params.large_area_px;
        storage << "max_candidates" << params.max_candidates;
        storage << "max_results" << params.max_results;
        storage << "max_box_overlap" << params.max_box_overlap;
        storage << "rank_by" << to_string(params.rank_by);

        storage << "color" << "{";
        storage << "ranges" << "[";
        for (const HsvRange& range : params.color.ranges) {
            write_range(storage, range);
        }
        storage << "]";
        storage << "open_kernel_px" << params.color.open_kernel_px;
        storage << "close_kernel_px" << params.color.close_kernel_px;
        storage << "}";

        const ShapeParams& shape = params.shape;
        storage << "shape" << "{";
        storage << "type" << to_string(shape.type);
        storage << "min_score" << shape.min_score;
        storage << "min_aspect_ratio" << shape.min_aspect_ratio;
        storage << "max_aspect_ratio" << shape.max_aspect_ratio;
        storage << "min_angle_deg" << shape.min_angle_deg;
        storage << "max_angle_deg" << shape.max_angle_deg;
        storage << "max_tilt_deg" << shape.max_tilt_deg;
        storage << "merge_stacked_blobs" << (shape.merge_stacked_blobs ? 1 : 0);
        storage << "max_stack_gap" << shape.max_stack_gap;
        storage << "polygon_vertices" << shape.polygon_vertices;
        storage << "hu_method" << to_string(shape.hu_method);
        storage << "template_hu_moments" << "[:";
        for (const double value : shape.template_hu_moments) {
            storage << value;
        }
        storage << "]";
        storage << "}";

        storage << "debug" << "{";
        storage << "log_level" << to_string(params.debug.log_level);
        storage << "output_dir" << params.debug.output_dir;
        storage << "}";
        text = strip_yaml_directive(storage.releaseAndGetString());
    } catch (const cv::Exception&) {
        return Status::kWriteFailed;
    }
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    return internal::write_file(path, bytes) ? Status::kOk : Status::kWriteFailed;
}

}  // namespace opencia
