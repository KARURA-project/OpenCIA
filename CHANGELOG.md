# Changelog

## 1.0.0 (unreleased)

This is the first release planned for the rewritten C++17 library.
Projects using the legacy `openCIA::DetectObject` API can follow the
[migration guide](docs/guide.md#migrating-from-the-original-opencia).

- Add local packaging for APT, Homebrew, WinGet, Cargo and uv.
- Make sample generation independent of C++ argument evaluation order.
- Detect circles, ellipses, triangles, rectangles, convex polygons and traffic cones.
  Match custom shapes using Hu moments from a reference image.
- Inspect shape scores and rejection reasons in the API or CLI. Save annotated
  images or export detections as JSON.
- Tune HSV ranges interactively and share settings in YAML, JSON or XML.
- Estimate heading, distance and altitude from camera measurements.
- Build with OpenCV 4.6 or later using CMake or colcon.
- Fix missed detections in scenes with more than 255 blobs and incomplete
  ellipse results in the legacy implementation.
- Reject invalid numeric arguments and unsupported CLI options. The benchmark
  accepts 1 to 1,000,000 measured runs after one warm-up.
