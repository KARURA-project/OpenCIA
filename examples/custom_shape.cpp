// Detect a shape that has no built-in model, here an arrow, by comparing Hu moments with a
// reference picture.
//
//   example_custom_shape samples/arrow_reference.png samples/arrow_scene.jpg
//
// The reference is a dark shape on a light background. Hu moments do not change when the
// shape is moved, scaled or rotated, so the arrow is found at any size and angle.
#include <cstdio>

#include "opencia/opencia.hpp"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: example_custom_shape <reference.png> <scene.jpg>\n");
        return 2;
    }

    // 1. Learn the reference: the largest dark blob of the reference picture.
    opencia::DetectorParams learn;
    learn.color.ranges = {opencia::HsvRange{0, 179, 0, 255, 0, 80}};  // Any hue, dark.
    learn.shape = opencia::ShapeParams::defaults_for(opencia::Shape::kAny);
    learn.rank_by = opencia::RankBy::kArea;
    const opencia::DetectionResult reference = opencia::detect_file(argv[1], learn);
    if (reference.best() == nullptr) {
        std::fprintf(stderr, "no dark shape in %s\n", argv[1]);
        return 1;
    }
    const opencia::HuMoments& hu = reference.best()->hu_moments;
    std::printf("reference Hu moments:");
    for (const double value : hu) {
        std::printf(" %.4g", value);
    }
    std::printf("\n");

    // 2. Look for blue blobs with the same shape in the scene.
    opencia::DetectorParams params;
    params.color.ranges = {opencia::presets::blue()};
    params.shape = opencia::ShapeParams::defaults_for(opencia::Shape::kTemplate);
    params.shape.template_hu_moments.assign(hu.begin(), hu.end());
    const opencia::DetectionResult result = opencia::detect_file(argv[2], params);
    if (!result.ok()) {
        std::fprintf(stderr, "%s\n", result.message.c_str());
        return 1;
    }
    for (const opencia::Detection& d : result.detections) {
        std::printf("found: %s\n", opencia::format_label(d, 1).c_str());
    }
    for (const opencia::Detection& d : result.rejected) {
        std::printf("other: %s\n", opencia::format_label(d, 0).c_str());
    }
    return result.detections.empty() ? 1 : 0;
}
