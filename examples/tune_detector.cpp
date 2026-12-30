// Tune the detector on a picture with trackbars and see why each blob is accepted or not
// (the successor of openCIA::PickupObjectStatus).
//
//   example_tune_detector samples/red_markers.jpg config/red_ellipses.yaml tuned.yaml
//
// Trackbars change the HSV range, the minimum score and the minimum area; the picture is
// redrawn after every change. Click a blob to print its score, aspect ratio, Hu moments
// and, for rejected blobs, the reason. Keys: m = show the mask, d = show or hide rejected
// candidates, s = save the annotated picture, Esc / q / Enter = finish and save.
#include <iostream>
#include <string>

#include "opencia/gui.hpp"
#include "opencia/opencia.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: example_tune_detector <image> [start.yaml] [output.yaml]\n";
        return 2;
    }
    opencia::LoadedImage loaded;
    if (opencia::load_image(argv[1], loaded) != opencia::Status::kOk) {
        std::cerr << "cannot read " << argv[1] << "\n";
        return 1;
    }
    opencia::DetectorParams params;
    params.max_results = 10;
    if (argc > 2 && opencia::load_params(argv[2], params) != opencia::Status::kOk) {
        std::cerr << "cannot load " << argv[2] << "\n";
        return 1;
    }

    // The 's' key saves "<image>_opencia.jpg" next to the input.
    const std::string save_stem = std::string(argv[1]);
    const opencia::DetectorParams tuned =
        opencia::run_detection_tuner(loaded.image, params, save_stem);

    if (argc > 3) {
        if (opencia::save_params(argv[3], tuned) != opencia::Status::kOk) {
            std::cerr << "cannot write " << argv[3] << "\n";
            return 1;
        }
        std::cout << "saved " << argv[3] << "\n";
    }
    return 0;
}
