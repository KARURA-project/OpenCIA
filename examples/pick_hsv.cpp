// Find the HSV range of a target by clicking on it (the successor of openCIA::PickupHSV).
//
//   example_pick_hsv samples/orange_cone.jpg cone.yaml
//
// Left-click several points on the target: in the light, in the shade, near the edges.
// Every click prints the pixel's HSV value and the smallest range that covers all clicks
// so far; a second window shows the mask of that range. Right-click prints a value without
// adding it, r starts over, Esc / q / Enter finishes. The range is saved as a parameter
// file that the detector and opencia_cli can load.
#include <iostream>

#include "opencia/gui.hpp"
#include "opencia/opencia.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: example_pick_hsv <image> [output.yaml]\n";
        return 2;
    }
    opencia::LoadedImage loaded;
    if (opencia::load_image(argv[1], loaded) != opencia::Status::kOk) {
        std::cerr << "cannot read " << argv[1] << "\n";
        return 1;
    }

    const opencia::HsvRange range = opencia::run_hsv_picker(loaded.image);

    if (argc > 2) {
        opencia::DetectorParams params;
        params.color.ranges = {range};
        if (opencia::save_params(argv[2], params) != opencia::Status::kOk) {
            std::cerr << "cannot write " << argv[2] << "\n";
            return 1;
        }
        std::cout << "saved " << argv[2] << "\n";
    }
    return 0;
}
