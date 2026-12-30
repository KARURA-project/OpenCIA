// Runs the real GUI, camera and CLI sources against the scripted fakes in test/fakes, so
// that windows, clicks, key presses and cameras are tested without a display or a device.
#include <cstdio>
#include <cstdlib>
#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "opencia/gui.hpp"
#include "opencia/opencia.hpp"

// tools/opencia_cli.cpp exports this name instead of main() for the Cargo build.
extern "C" int opencia_main(int argc, const char* const* argv) noexcept;

namespace {

namespace fs = std::filesystem;
using opencia::Status;

constexpr int kEscape = 27;
constexpr int kNoKey = -1;
const char* const kTuner = "openCIA tuner";
const char* const kPicker = "openCIA HSV picker";
const char* const kPickerMask = "openCIA HSV picker - mask";

fs::path g_dir;

int cli(const std::vector<std::string>& arguments) {
    std::vector<const char*> argv = {"opencia_cli"};
    for (const std::string& argument : arguments) {
        argv.push_back(argument.c_str());
    }
    return opencia_main(static_cast<int>(argv.size()), argv.data());
}

// A red disk, a red square and one red speck on gray.
cv::Mat make_scene() {
    cv::Mat image(300, 400, CV_8UC3, cv::Scalar(100, 100, 100));
    cv::circle(image, {100, 150}, 40, cv::Scalar(30, 20, 220), cv::FILLED);
    cv::rectangle(image, cv::Rect(260, 110, 80, 80), cv::Scalar(30, 20, 220), cv::FILLED);
    cv::rectangle(image, cv::Rect(200, 20, 4, 4), cv::Scalar(30, 20, 220), cv::FILLED);
    return image;
}

opencia::DetectorParams circle_params() {
    opencia::DetectorParams params;
    params.shape = opencia::ShapeParams::defaults_for(opencia::Shape::kCircle);
    params.debug.log_level = opencia::LogLevel::kOff;
    return params;
}

std::string write_scene(const std::string& name) {
    const std::string path = (g_dir / name).string();
    CHECK_EQ(opencia::save_image(path, make_scene()), Status::kOk);
    return path;
}

// Run @p action during one waitKey() call and report no key.
std::function<int()> act(const std::function<void()>& action) {
    return [action] {
        action();
        return kNoKey;
    };
}

int shown_pixels(const char* window) {
    return cv::countNonZero(fake_gui::state().windows.at(window));
}

// ---------------------------------------------------------------------------------------

void test_picker() {
    int mask_before = -1;
    int mask_after = -1;
    fake_gui::script({
        act([&] {
            mask_before = shown_pixels(kPickerMask);
            fake_gui::state().click(cv::EVENT_MOUSEMOVE, 100, 150);  // Ignored.
            fake_gui::state().click(cv::EVENT_RBUTTONDOWN, 5, 5);    // Printed, not added.
            fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 100, 150);
        }),
        act([&] { mask_after = shown_pixels(kPickerMask); }),
        fake_gui::key('q'),
    });
    const opencia::HsvRange range = opencia::run_hsv_picker(make_scene());
    CHECK_EQ(mask_before, 0);
    // Disk, square and speck share the sampled color.
    CHECK(mask_after > 11000 && mask_after < 12000);
    CHECK(range.contains(cv::Vec3b(178, 232, 220)));
    CHECK(!range.contains(cv::Vec3b(0, 0, 100)));  // The background.
    CHECK(fake_gui::state().windows.empty());
}

void test_picker_reset_and_scaling() {
    cv::Size window_size;
    fake_gui::script({
        act([&] {
            window_size = fake_gui::state().windows.at(kPicker).size();
            // Half-size window: (50, 75) is the center of the disk. Clicks outside are clamped.
            fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 50, 75);
            fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 5000, -5);
        }),
        fake_gui::key('r'),
        act([] { CHECK_EQ(shown_pixels(kPickerMask), 0); }),
        fake_gui::key('\r'),
    });
    const opencia::HsvRange range = opencia::run_hsv_picker(make_scene(), 200);
    CHECK_EQ(window_size, cv::Size(200, 150));
    // No samples are left after the reset: the full range.
    CHECK(range.h_min == 0 && range.h_max == 179 && range.s_min == 0 && range.v_max == 255);

    // Closing the window ends the tool too.
    fake_gui::script({act([] { fake_gui::state().visible = false; }), [] {
                          CHECK(false);
                          return kEscape;
                      }});
    opencia::run_hsv_picker(make_scene());
    CHECK_EQ(fake_gui::state().steps.size(), 1U);
}

void test_tuner_trackbars() {
    opencia::DetectorParams params = circle_params();
    params.color.ranges.clear();  // The tuner adds a range to work on.
    fake_gui::script({
        act([] {
            auto& bars = fake_gui::state().trackbars;
            CHECK_EQ(bars.at("min score %"), 88);
            CHECK_EQ(bars.at("min area"), 50);
            CHECK_EQ(bars.at("H max"), 179);
            bars["H min"] = 160;
            bars["H max"] = 10;
            bars["S min"] = 80;
            bars["V min"] = 100;
            bars["min score %"] = 70;
            bars["min area"] = 20;
        }),
        act([] {
            // S min > S max is reported, and the tool stays usable.
            fake_gui::state().trackbars["S max"] = 10;
        }),
        act([] { fake_gui::state().trackbars["S max"] = 255; }),
        fake_gui::key('\n'),
    });
    const opencia::DetectorParams tuned = opencia::run_detection_tuner(make_scene(), params);
    CHECK_EQ(tuned.color.ranges.size(), 1U);
    CHECK(tuned.color.ranges[0].h_min == 160 && tuned.color.ranges[0].h_max == 10);
    CHECK(tuned.color.ranges[0].s_min == 80 && tuned.color.ranges[0].s_max == 255);
    CHECK_NEAR(tuned.shape.min_score, 0.70, 1e-9);
    CHECK_NEAR(tuned.min_area_px, 20.0, 1e-9);
    CHECK(tuned.validate().empty());
    CHECK(fake_gui::state().windows.empty());
}

void test_tuner_keys_and_clicks() {
    const std::string stem = (g_dir / "tuned").string();
    cv::Mat with_rejected;
    cv::Mat without_rejected;
    cv::Mat mask_view;
    const auto window = [] { return fake_gui::state().windows.at(kTuner); };
    fake_gui::script({
        act([&] {
            with_rejected = window();
            fake_gui::state().click(cv::EVENT_MOUSEMOVE, 0, 0);
            fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 5, 5);      // Background.
            fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 100, 150);  // Accepted disk.
            fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 300, 150);  // Rejected square.
            fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 201, 21);   // Noise.
        }),
        fake_gui::key('d'),
        act([&] { without_rejected = window(); }),
        fake_gui::key('m'),
        act([&] { mask_view = window(); }),
        fake_gui::key('m'),
        fake_gui::key('s'),
        fake_gui::key('x'),  // Unassigned.
        fake_gui::key(kEscape),
    });
    opencia::run_detection_tuner(make_scene(), circle_params(), stem);
    CHECK(cv::norm(with_rejected, without_rejected, cv::NORM_L1) > 0.0);
    CHECK_EQ(mask_view.at<cv::Vec3b>(5, 5), cv::Vec3b(0, 0, 0));
    opencia::LoadedImage saved;
    CHECK_EQ(opencia::load_image(stem + "_opencia.jpg", saved), Status::kOk);
    CHECK_EQ(saved.image.size(), cv::Size(400, 300));

    // Without a stem, 's' does nothing; with an unwritable one it reports the failure.
    fake_gui::script({fake_gui::key('s'), fake_gui::key(kEscape)});
    opencia::run_detection_tuner(make_scene(), circle_params());
    CHECK(!fs::exists("_opencia.jpg"));
    fake_gui::script({fake_gui::key('s'), fake_gui::key(kEscape)});
    const fs::path missing = g_dir / "missing" / "x";
    opencia::run_detection_tuner(make_scene(), circle_params(), missing.string());
    CHECK(!fs::exists(missing.parent_path()));

    // A click before any valid detection has no labels to look at.
    opencia::DetectorParams invalid = circle_params();
    invalid.max_results = 0;
    fake_gui::script({act([] { fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 100, 150); }),
                      act([] { fake_gui::state().visible = false; })});
    opencia::run_detection_tuner(make_scene(), invalid);
    CHECK(fake_gui::state().steps.empty());
}

void test_show_detections() {
    const opencia::DetectionResult result = opencia::detect(make_scene(), circle_params());
    CHECK_EQ(result.detections.size(), 1U);
    fake_gui::script({fake_gui::key('k')});
    CHECK_EQ(opencia::show_detections(make_scene(), result, "view", 1, 100), 'k');
    CHECK_EQ(fake_gui::state().windows.at("view").size(), cv::Size(100, 75));
}

void test_cli_gui_commands() {
    const std::string scene = write_scene("scene.png");
    const std::string out = (g_dir / "picked.yaml").string();
    fake_gui::script({act([] { fake_gui::state().click(cv::EVENT_LBUTTONDOWN, 100, 150); }),
                      fake_gui::key('q')});
    CHECK_EQ(cli({"pick", scene, "--out", out}), 0);
    opencia::DetectorParams params;
    CHECK_EQ(opencia::load_params(out, params), Status::kOk);
    CHECK(params.color.ranges.size() == 1 && params.color.ranges[0].wraps_hue());

    fake_gui::script({act([] { fake_gui::state().trackbars["min area"] = 77; }), fake_gui::key('s'),
                      fake_gui::key('q')});
    CHECK_EQ(cli({"tune", scene, "--shape", "circle", "--out", out}), 0);
    CHECK_EQ(opencia::load_params(out, params), Status::kOk);
    CHECK_EQ(params.shape.type, opencia::Shape::kCircle);
    CHECK_NEAR(params.min_area_px, 77.0, 1e-9);
    CHECK(fs::exists(g_dir / "scene_opencia.jpg"));

    fake_gui::script({});
    CHECK_EQ(cli({"tune", scene}), 0);
    CHECK_EQ(cli({"tune"}), 2);
    CHECK_EQ(cli({"pick", scene, "--scale", "7"}), 2);
    CHECK_EQ(cli({"pick", (g_dir / "missing.png").string()}), 1);

    // Any key shows the next image; q and Esc stop.
    const std::string second = write_scene("second.png");
    for (const int stop : {static_cast<int>('q'), kEscape}) {
        fake_gui::script({fake_gui::key(' '), fake_gui::key(stop), fake_gui::key(' ')});
        CHECK_EQ(cli({"detect", scene, second, scene, "--show"}), 0);
        CHECK_EQ(fake_gui::state().steps.size(), 1U);
    }
}

void test_cli_reports_exceptions() {
    const std::string scene = write_scene("scene.png");
    fake_gui::script({[]() -> int { throw std::runtime_error("display lost"); }});
    CHECK_EQ(cli({"pick", scene}), 1);
    fake_gui::script({[]() -> int { throw 42; }});
    CHECK_EQ(cli({"pick", scene}), 1);
}

void test_opencv_camera() {
    auto& camera = fake_camera::state();
    camera = fake_camera::State();
    camera.frame = make_scene();
    opencia::CaptureOptions options;
    options.backend = opencia::CaptureBackend::kOpenCv;
    options.camera_index = 2;
    options.width = 640;
    options.height = 480;
    options.warmup_frames = 3;
    const std::string path = (g_dir / "capture.png").string();
    // Incomplete or invalid sizes must never open a camera or write a default-size frame.
    for (const auto& flag : {"--width", "--height"}) {
        CHECK_EQ(cli({"capture", path, "--backend", "opencv", flag, "320"}), 2);
    }
    for (const auto& value : {"0", "-1"}) {
        CHECK_EQ(cli({"capture", path, "--backend", "opencv", "--width", value, "--height", "240"}),
                 2);
    }
    for (const auto& size :
         {cv::Size(640, 0), cv::Size(0, 480), cv::Size(-1, 480), cv::Size(1, -1)}) {
        auto invalid = options;
        invalid.width = size.width;
        invalid.height = size.height;
        CHECK_EQ(opencia::capture_still(path, invalid), Status::kInvalidParams);
    }
    CHECK_EQ(camera.index, -1);
    CHECK(!std::filesystem::exists(path));
    CHECK_EQ(opencia::capture_still(path, options), Status::kOk);
    CHECK_EQ(camera.index, 2);
    CHECK_EQ(camera.reads, 4);
    CHECK_NEAR(camera.properties.at(cv::CAP_PROP_FRAME_WIDTH), 640.0, 0.0);
    CHECK_NEAR(camera.properties.at(cv::CAP_PROP_FRAME_HEIGHT), 480.0, 0.0);
    opencia::LoadedImage loaded;
    CHECK_EQ(opencia::load_image(path, loaded), Status::kOk);
    CHECK_NEAR(cv::norm(loaded.image, camera.frame, cv::NORM_INF), 0.0, 0.0);

    CHECK_EQ(cli({"capture", path, "--backend", "opencv", "--camera", "1"}), 0);
    CHECK_EQ(camera.index, 1);
    CHECK_EQ(cli({"capture", path, "--backend", "opencv", "--width", "320", "--height", "240"}), 0);
    CHECK_NEAR(camera.properties.at(cv::CAP_PROP_FRAME_WIDTH), 320.0, 0.0);
    CHECK_NEAR(camera.properties.at(cv::CAP_PROP_FRAME_HEIGHT), 240.0, 0.0);
    CHECK_EQ(opencia::capture_still((g_dir / "missing" / "x.png").string(), options),
             Status::kWriteFailed);

    camera.reads = 0;
    camera.good_reads = 3;  // Dies during the warm-up.
    CHECK_EQ(opencia::capture_still(path, options), Status::kCaptureFailed);
    camera.good_reads = 1000;
    camera.frame = cv::Mat();
    CHECK_EQ(opencia::capture_still(path, options), Status::kCaptureFailed);
    camera.opens = false;
    CHECK_EQ(opencia::capture_still(path, options), Status::kCaptureFailed);
    CHECK_EQ(cli({"capture", path, "--backend", "opencv"}), 1);
    camera.throws = true;
    CHECK_EQ(opencia::capture_still(path, options), Status::kCaptureFailed);
}

#ifndef _WIN32
// A shell script that takes the place of rpicam-jpeg and records its arguments.
void test_rpicam() {
    const char* old_path = std::getenv("PATH");
    const std::string saved_path = old_path != nullptr ? old_path : "";
    const fs::path bin = g_dir / "bin";
    fs::create_directories(bin);
    const auto install = [&](const std::string& body) {
        std::FILE* file = std::fopen((bin / "rpicam-still").string().c_str(), "w");
        CHECK(file != nullptr);
        if (file != nullptr) {
            std::fputs(("#!/bin/sh\n" + body).c_str(), file);
            std::fclose(file);
        }
        fs::permissions(bin / "rpicam-still", fs::perms::owner_all);
    };
    fake_camera::state() = fake_camera::State();
    fake_camera::state().frame = make_scene();

    opencia::CaptureOptions options;
    options.backend = opencia::CaptureBackend::kRpicam;
    const std::string path = (g_dir / "it's here.jpg").string();  // Needs shell quoting.

    // Not installed: rpicam alone is unsupported, auto falls back to OpenCV. The empty PATH
    // entry means the current directory.
    ::setenv("PATH", (":" + bin.string()).c_str(), 1);
    CHECK_EQ(opencia::capture_still(path, options), Status::kNotSupported);
    CHECK_EQ(cli({"capture", path, "--backend", "rpicam"}), 1);
    ::unsetenv("PATH");
    CHECK_EQ(opencia::capture_still(path, options), Status::kNotSupported);
    ::setenv("PATH", bin.string().c_str(), 1);
    CHECK_EQ(cli({"capture", path}), 0);
    CHECK_EQ(fake_camera::state().index, 0);
    fs::remove(path);

    // $5 is the output path in "-n -t MS -o PATH"; the rest is recorded next to the script.
    install("printf '%s\\n' \"$*\" > \"${0%/*}/arguments\"\n: > \"$5\"\n");
    options.width = 320;
    options.height = 240;
    options.timeout_ms = -5;  // Raised to 1.
    CHECK_EQ(opencia::capture_still(path, options), Status::kOk);
    CHECK(fs::exists(path));
    char recorded[1024] = {};
    std::FILE* file = std::fopen((bin / "arguments").string().c_str(), "r");
    CHECK(file != nullptr);
    if (file != nullptr) {
        CHECK(std::fgets(recorded, sizeof(recorded), file) != nullptr);
        std::fclose(file);
    }
    CHECK_EQ(std::string(recorded), "-n -t 1 -o " + path + " --width 320 --height 240\n");
    fs::remove(path);

    install("exit 0\n");  // Claims success without writing a picture.
    CHECK_EQ(opencia::capture_still(path, options), Status::kCaptureFailed);
    install("exit 3\n");
    CHECK_EQ(opencia::capture_still(path, options), Status::kCaptureFailed);
    ::setenv("PATH", saved_path.c_str(), 1);
}
#endif

}  // namespace

int main() {
    g_dir = check::fresh_dir("opencia_tools_test");
    return check::run({
        {"picker", test_picker},
        {"picker_reset_and_scaling", test_picker_reset_and_scaling},
        {"tuner_trackbars", test_tuner_trackbars},
        {"tuner_keys_and_clicks", test_tuner_keys_and_clicks},
        {"show_detections", test_show_detections},
        {"cli_gui_commands", test_cli_gui_commands},
        {"cli_reports_exceptions", test_cli_reports_exceptions},
        {"opencv_camera", test_opencv_camera},
#ifndef _WIN32
        {"rpicam", test_rpicam},
#endif
    });
}
