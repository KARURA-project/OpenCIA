// Detect objects in one picture, print what was found, and save an annotated copy.
//
//   example_detect_image samples/red_markers.jpg config/red_ellipses.yaml
//
// Without a parameter file, the detector looks for one red ellipse (the defaults).
#include <iostream>
#include <string>

#include "opencia/opencia.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: example_detect_image <image> [params.yaml]\n";
        return 2;
    }
    const std::string image_path = argv[1];

    opencia::DetectorParams params;
    if (argc > 2) {
        std::string error;
        if (opencia::load_params(argv[2], params, &error) != opencia::Status::kOk) {
            std::cerr << "cannot load " << argv[2] << ": " << error << "\n";
            return 1;
        }
    }

    opencia::Detector detector(params);
    const opencia::DetectionResult result = detector.detect_file(image_path);
    if (!result.ok()) {
        std::cerr << opencia::to_string(result.status) << ": " << result.message << "\n";
        return 1;
    }

    std::cout << result.detections.size() << " detection(s) in " << result.timing.total_ms
              << " ms\n";
    for (std::size_t i = 0; i < result.detections.size(); ++i) {
        const opencia::Detection& d = result.detections[i];
        // format_label() gives the same text as the annotated picture, for example
        // "#1 ellipse 98.4% (650, 950)": rank, shape, score and centroid.
        std::cout << "  " << opencia::format_label(d, static_cast<int>(i) + 1)
                  << "  offset from center: (" << d.offset_px.x << ", " << d.offset_px.y << ")\n";
    }
    // Rejected candidates explain why something was not detected.
    for (const opencia::Detection& d : result.rejected) {
        std::cout << "  rejected: " << opencia::format_label(d, 0) << "\n";
    }

    opencia::LoadedImage loaded;
    if (opencia::load_image(image_path, loaded) == opencia::Status::kOk) {
        opencia::DrawOptions options;
        options.draw_rejected = true;
        const std::string output = image_path + ".annotated.jpg";
        const auto status =
            opencia::save_image(output, opencia::annotate(loaded.image, result, options));
        if (status != opencia::Status::kOk) {
            std::cerr << "cannot save " << output << ": " << opencia::to_string(status) << "\n";
            return 1;
        }
        std::cout << "saved " << output << "\n";
    } else {
        std::cerr << "cannot reload " << image_path << " for annotation\n";
        return 1;
    }
    return 0;
}
