// Get an HSV range without a screen: sample a disk around a point you know lies on the
// target. Handy on a robot or a Raspberry Pi without a desktop.
//
//   example_hsv_from_region samples/orange_cone.jpg 560 420 60
//
// Prints the range in the forms that a parameter file and opencia_cli accept.
#include <cstdio>
#include <cstdlib>
#include <opencv2/imgproc.hpp>
#include <vector>

#include "opencia/opencia.hpp"

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fprintf(stderr, "usage: example_hsv_from_region <image> <x> <y> <radius>\n");
        return 2;
    }
    opencia::LoadedImage loaded;
    if (opencia::load_image(argv[1], loaded) != opencia::Status::kOk) {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    const cv::Point center(std::atoi(argv[2]), std::atoi(argv[3]));
    const int radius = std::atoi(argv[4]);

    cv::Mat hsv;
    cv::cvtColor(loaded.image, hsv, cv::COLOR_BGR2HSV);
    std::vector<cv::Vec3b> samples;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            const cv::Point p = center + cv::Point(dx, dy);
            if (dx * dx + dy * dy <= radius * radius && p.inside({{0, 0}, hsv.size()})) {
                samples.push_back(hsv.at<cv::Vec3b>(p));
            }
        }
    }
    if (samples.empty()) {
        std::fprintf(stderr, "the disk lies outside the image\n");
        return 1;
    }

    // The margins widen the range a little beyond the samples (hue +-5, S and V +-30).
    const opencia::HsvRange r = opencia::suggest_hsv_range(samples, 5, 30);
    std::printf("%zu samples\n", samples.size());
    std::printf("YAML:  - { h_min: %d, h_max: %d, s_min: %d, s_max: %d, v_min: %d, v_max: %d }\n",
                r.h_min, r.h_max, r.s_min, r.s_max, r.v_min, r.v_max);
    std::printf("CLI:   --color %d,%d,%d,%d,%d,%d\n", r.h_min, r.h_max, r.s_min, r.s_max, r.v_min,
                r.v_max);
    return 0;
}
