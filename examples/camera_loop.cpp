// Take pictures in a loop and steer towards the best detection: the usual robot use.
//
//   example_camera_loop config/orange_cone.yaml 10
//
// capture_still() runs rpicam-jpeg on a Raspberry Pi and uses OpenCV elsewhere. The
// detector is created once and reused, so its buffers are not reallocated every frame.
// The heading correction assumes a 66 degree horizontal field of view (Raspberry Pi
// Camera Module 3); change kFieldOfViewDeg for your camera.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "opencia/opencia.hpp"

namespace {
constexpr double kFieldOfViewDeg = 66.0;
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: example_camera_loop <params.yaml> [frames]\n");
        return 2;
    }
    opencia::DetectorParams params;
    std::string error;
    if (opencia::load_params(argv[1], params, &error) != opencia::Status::kOk) {
        std::fprintf(stderr, "cannot load %s: %s\n", argv[1], error.c_str());
        return 1;
    }
    const int frames = argc > 2 ? std::atoi(argv[2]) : 10;

    opencia::Detector detector(params);
    opencia::CaptureOptions capture;
    capture.width = 2304;
    capture.height = 1296;
    const std::string frame_path = "opencia_frame.jpg";

    for (int i = 0; i < frames; ++i) {
        const opencia::Status status = opencia::capture_still(frame_path, capture);
        if (status != opencia::Status::kOk) {
            std::fprintf(stderr, "capture failed: %s\n", opencia::to_string(status));
            return 1;
        }
        const opencia::DetectionResult result = detector.detect_file(frame_path);
        const opencia::Detection* target = result.best();
        if (target == nullptr) {
            std::printf("frame %d: nothing found (%.0f ms)\n", i, result.timing.total_ms);
            continue;
        }
        const opencia::CameraModel camera = opencia::CameraModel::from_field_of_view(
            result.image_size, kFieldOfViewDeg * opencia::kPi / 180.0);
        const double heading_deg =
            camera.horizontal_angle(target->centroid_px) * 180.0 / opencia::kPi;
        std::printf("frame %d: %s, turn %+.1f deg (%.0f ms)\n", i,
                    opencia::format_label(*target, 1).c_str(), heading_deg, result.timing.total_ms);
    }
    return 0;
}
