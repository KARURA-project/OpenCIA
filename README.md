# openCIA

[日本語版はこちら](README.ja.md)

[![CI](https://github.com/KARURA-project/OpenCIA/actions/workflows/ci.yml/badge.svg)](https://github.com/KARURA-project/OpenCIA/actions/workflows/ci.yml)
[![MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
[![Release](https://img.shields.io/github/v/release/KARURA-project/OpenCIA)](https://github.com/KARURA-project/OpenCIA/releases)

openCIA is a C++ library that detects objects by color and shape. Use it to find
red markers in a field, traffic cones on a road or a blue arrow on a sign.
Each detection includes a position and a shape score. You can also inspect
why the detector rejected a candidate.

![Two traffic cones found, an orange ball rejected](docs/images/orange_cone_result.jpg)

openCIA uses OpenCV to select pixels by HSV range, group connected pixels
and fit a geometric model to each group. It requires no training data.
Designed for small robots and CanSats, it also runs on a Raspberry Pi Zero 2 W.

[Contributing](CONTRIBUTING.md) · [Report a vulnerability](SECURITY.md) · [Changelog](CHANGELOG.md)

[Build packages locally](packaging/README.md) · [Third-party licenses](THIRD_PARTY.md)

- C++17, OpenCV 4.6.0 or newer (OpenCV 5.x included)
- CI targets Linux, macOS and Windows. You can build with colcon without ROS.
- Built-in shapes: circle, ellipse, triangle, rectangle, convex polygon with
  any number of corners, and upright traffic cone. Any other shape can be
  matched against a reference picture, or you can match on color alone.
- A command-line tool, interactive tuning tools and seven example programs

## Contents

- [Install the CLI](#install-the-cli)
- [Try it in five minutes](#try-it-in-five-minutes)
- [Use it in your project](#use-it-in-your-project)
- [The command-line tool](#the-command-line-tool)
- [Examples](#examples)
- [Finding the right parameters](#finding-the-right-parameters)
- [Documentation](#documentation)
- [Repository layout](#repository-layout)
- [License](#license)

## Install the CLI

Choose one method. After installation, open a new terminal and run `opencia_cli version`.

### Windows x64

```powershell
winget install --exact --id KARURA.OpenCIA --source winget
```

Without WinGet, extract the entire [portable ZIP](https://github.com/KARURA-project/OpenCIA/releases/latest) and keep the DLLs beside the executable.

### macOS

```sh
brew install karura-project/tap/opencia
```

### Ubuntu 24.04 (AMD64 / ARM64)

First [add the signing key and APT source](https://github.com/KARURA-project/opencia-apt#readme). The package includes the C++ development files.

```sh
sudo apt update
sudo apt install opencia
```

### Cargo / uv (Linux / macOS)

Both commands build from source. Install CMake, a C++17 compiler and OpenCV 4.6 or later with shared libraries and development headers. Use Cargo (Rust 1.75+) or uv (Python 3.9+).

```sh
cargo install --locked --git https://github.com/KARURA-project/OpenCIA.git --tag v1.0.0 opencia-cli
```

```sh
uv tool install https://github.com/KARURA-project/OpenCIA/releases/download/v1.0.0/opencia_cli-1.0.0.tar.gz
```

## Try it in five minutes

On Ubuntu or Raspberry Pi OS:

```bash
sudo apt install cmake g++ libopencv-dev
```

```bash
git clone https://github.com/KARURA-project/OpenCIA.git
```

```bash
cd OpenCIA && cmake -S . -B build && cmake --build build -j4
```

Then run the detector on one of the sample pictures:

```bash
build/opencia_cli detect samples/red_markers.jpg --config config/red_ellipses.yaml --save
```

```text
samples/red_markers.jpg: 1280x720 4 detection(s), 15.6 ms
  #1 ellipse 97.9% (330, 540) box=(268, 500, 124, 80) area=7875 offset=(-310.0, -180.0)
  #2 ellipse 97.5% (960, 560) box=(896, 519, 128, 83) area=8320 offset=(+320.1, -200.1)
  #3 ellipse 97.3% (360, 240) box=(312, 210, 96, 60) area=4574 offset=(-280.0, +120.0)
  #4 ellipse 96.9% (929, 255) box=(884, 226, 92, 58) area=4225 offset=(+289.9, +104.9)
```

Each row gives the rank, shape, score, centroid, bounding box, area and
offset from the image center. Positive x points right and positive y points up.
`--save` writes the annotated image to `samples/red_markers_opencia.jpg`.

Add `--rejected` to include rejected candidates in both the output and the image.
The red box scores 80.2% as an ellipse, below the 88% threshold. It appears
in gray with the label `low_score`.

![Four red markers and a rejected red box](docs/images/red_markers_result.jpg)

Run `ctest --test-dir build --output-on-failure` to check the library, CLI
argument handling and detection counts for selected [sample images](samples/README.md).

## Use it in your project

### As a git submodule (recommended)

```bash
git submodule add https://github.com/KARURA-project/OpenCIA.git third_party/opencia
```

```cmake
add_subdirectory(third_party/opencia)
target_link_libraries(my_robot PRIVATE opencia::opencia)
```

When openCIA is added with `add_subdirectory`, it builds only the libraries.
It does not build its tools, tests or examples, does not add install rules,
and leaves your compiler flags and build type alone. If your project already
called `find_package(OpenCV)`, openCIA uses that OpenCV. Each part can be
switched back on with an option, for example
`set(OPENCIA_BUILD_TOOLS ON)` before `add_subdirectory`.

Two targets are available:

| Target | Contents | Needs |
| --- | --- | --- |
| `opencia::opencia` | detector, drawing, file I/O, camera geometry | OpenCV core, imgproc, imgcodecs |
| `opencia::gui` | HSV picker, interactive tuner, result viewer | OpenCV highgui and a display |

Flight software should link only `opencia::opencia`. After
`add_subdirectory`, the variable `OPENCIA_HAVE_GUI` tells you whether
`opencia::gui` exists.

People who clone your project need `git clone --recurse-submodules`, or
`git submodule update --init` after a plain clone.

### In a ROS 2 workspace

The repository contains a `package.xml` with `<build_type>cmake</build_type>`,
so if it sits inside a colcon workspace (as a submodule or a plain clone),
`colcon build` builds and installs it like any other package. A ROS package
then declares `<depend>opencia</depend>` and uses:

```cmake
find_package(opencia REQUIRED)
target_link_libraries(my_node opencia::opencia)
```

To send openCIA's log messages to the ROS logger, see
[Logging](docs/guide.md#logging-and-debug-pictures) in the guide.

### Installed system-wide

```bash
cmake -S . -B build && cmake --build build -j4 && sudo cmake --install build
```

Afterwards `find_package(opencia REQUIRED)` works in any CMake project.

### A first program

```cpp
#include <opencia/opencia.hpp>

int main() {
    opencia::DetectorParams params;
    params.color.ranges = {opencia::presets::orange()};
    params.shape = opencia::ShapeParams::defaults_for(opencia::Shape::kColorCone);

    opencia::Detector detector(params);  // Keep it; it reuses its buffers.
    const opencia::DetectionResult result = detector.detect_file("frame.jpg");

    if (const opencia::Detection* cone = result.best()) {
        // Pixels to the right of the image center, ready for a steering controller.
        double error_px = cone->offset_px.x;
    }
}
```

`result.detections` holds the accepted objects, best first, and
`result.rejected` holds the candidates that failed, each with a
`reject_reason`. All positions are in pixels of the original picture.

## The command-line tool

`opencia_cli` covers the everyday work. Run `opencia_cli --help` for every
option.

| Command | What it does |
| --- | --- |
| `detect <images or folders>` | Detect and print results. `--save` writes annotated pictures, `--show` opens them in a window, `--json` prints machine-readable output. |
| `pick <image>` | Click on the target to get its HSV range. |
| `tune <image>` | Adjust color, score and area with trackbars and watch the result change. |
| `hu <image>` | Print the Hu moments of the largest blob, for matching custom shapes. |
| `bench <image>` | Show how long each stage takes. |
| `config <file>` | Write a parameter file to start from. |
| `capture <file>` | Take a picture (rpicam on a Raspberry Pi, OpenCV elsewhere). Set both `--width` and `--height` to positive integers or omit both. |
| `brightness <image>` | Print the mean brightness, for example to detect daylight. |

Most options can be given on the command line or in a parameter file
(YAML, JSON or XML); options on the command line win:

```bash
build/opencia_cli detect photos/ --shape cone --color orange --scale 0.5 --save
```

## Examples

The `examples/` folder holds short programs that each do one job. They use
only the public API, so you can copy one into your project as a starting
point. They are built into `build/examples/`.

| Program | Shows how to |
| --- | --- |
| `detect_image.cpp` | detect objects in a file, print them and save an annotated copy |
| `pick_hsv.cpp` | find the HSV range of a target by clicking on it (needs a display) |
| `hsv_from_region.cpp` | get an HSV range without a display, from a point on the target |
| `tune_detector.cpp` | tune the parameters with trackbars and save them (needs a display) |
| `camera_loop.cpp` | take pictures in a loop and compute the heading to the target |
| `marker_altitude.cpp` | estimate the camera height from four markers on the ground |
| `custom_shape.cpp` | find an arbitrary shape (an arrow) with a reference picture |

For example:

```bash
build/examples/example_marker_altitude samples/markers_from_above.jpg
```

```text
altitude: 2.999 m (median of 4 edges: 3.001 2.998 3.002 2.996)
```

The sample was rendered 3.0 m above the markers, so the estimate is off by
about a millimeter.

## Finding the right parameters

The sample pictures work with the shipped settings, but your camera and
lighting will need their own. A good order is:

1. Take pictures in the real conditions: the real camera, the real light,
   the distances you care about.
2. Find the color with `opencia_cli pick photo.jpg --out mine.yaml`. Click
   the target in light and in shade.
3. Run `opencia_cli tune photo.jpg --config mine.yaml --out mine.yaml` and
   click on blobs to see why they are accepted or rejected.
4. Check a whole folder with
   `opencia_cli detect photos/ --config mine.yaml --save --rejected`.

The guide explains every parameter and what each score means:
[Choosing parameters](docs/guide.md#choosing-parameters).

## Documentation

- [docs/guide.md](docs/guide.md): how detection works, every shape and
  parameter, debugging, speed, camera geometry, and migrating from the
  original openCIA
- [samples/README.md](samples/README.md): the sample pictures and the results
  they give
- [CHANGELOG.md](CHANGELOG.md): what changed between versions
- The header files in `include/opencia/` document every public function

## Repository layout

| Path | Contents |
| --- | --- |
| `include/opencia/` | public headers; `opencia.hpp` includes the core API |
| `src/` | implementation |
| `tools/` | `opencia_cli` and the generator of the sample pictures |
| `examples/` | example programs |
| `samples/` | sample pictures |
| `config/` | example parameter files |
| `test/` | unit tests and the sample check |
| `docs/` | the guide in English and Japanese |

## License

MIT; see [LICENSE](LICENSE). The sample pictures are generated by
`tools/make_samples.cpp` and fall under the same license.

Run `doxygen Doxyfile` from the repository root and open `build-docs/html/index.html` for the [C++ API](docs/api.md).
