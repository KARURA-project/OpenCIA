// Estimate how high a downward-looking camera is, from four markers on the ground placed
// at the corners of a square with a known side (the successor of
// openCIA::CalculateAltitudeFromImage).
//
//   example_marker_altitude samples/markers_from_above.jpg
//
// samples/markers_from_above.jpg was rendered 3.0 m above a 0.85 m square with a pinhole
// camera of 90 degrees horizontal field of view, so the program should print about 3.0 m.
#include <cstdio>
#include <vector>

#include "opencia/opencia.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: example_marker_altitude <image>\n");
        return 2;
    }
    constexpr double kSideM = 0.85;
    constexpr double kFieldOfViewDeg = 90.0;

    // Seen from above, round markers stay round.
    opencia::DetectorParams params;
    params.shape = opencia::ShapeParams::defaults_for(opencia::Shape::kCircle);
    params.max_results = 4;
    const opencia::DetectionResult result = opencia::detect_file(argv[1], params);
    if (!result.ok() || result.detections.size() < 2) {
        std::fprintf(stderr, "need at least two markers, found %zu\n", result.detections.size());
        return 1;
    }

    std::vector<cv::Point2d> markers;
    for (const opencia::Detection& d : result.detections) {
        markers.push_back(d.centroid_px);
        std::printf("marker at (%.1f, %.1f), score %.1f%%\n", d.centroid_px.x, d.centroid_px.y,
                    d.score * 100.0);
    }
    const opencia::CameraModel camera = opencia::CameraModel::from_field_of_view(
        result.image_size, kFieldOfViewDeg * opencia::kPi / 180.0, opencia::Projection::kPinhole);
    const opencia::AltitudeEstimate estimate =
        opencia::estimate_altitude_from_markers(markers, kSideM, camera);
    if (!estimate.valid) {
        std::fprintf(stderr, "altitude could not be estimated\n");
        return 1;
    }
    std::printf("altitude: %.3f m (median of %zu edges:", estimate.altitude,
                estimate.edge_altitudes.size());
    for (const double edge : estimate.edge_altitudes) {
        std::printf(" %.3f", edge);
    }
    std::printf(")\n");
    return 0;
}
