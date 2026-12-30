# openCIA guide

[日本語](guide.ja.md) · [Back to the README](../README.md)

This guide explains how openCIA decides what it found, what every parameter
does, and how to find out why something was or was not detected. The README
covers installation and a first run.

- [How detection works](#how-detection-works)
- [Shapes and scores](#shapes-and-scores)
- [Choosing parameters](#choosing-parameters)
- [Parameter reference](#parameter-reference)
- [Logging and debug pictures](#logging-and-debug-pictures)
- [Speed](#speed)
- [Camera geometry](#camera-geometry)
- [Known limits](#known-limits)
- [Building on each platform](#building-on-each-platform)
- [Migrating from the original openCIA](#migrating-from-the-original-opencia)

## How detection works

Every picture goes through the same eight steps.

```mermaid
flowchart LR
    A[Picture] --> B[Shrink]
    B --> C[HSV mask]
    C --> D[Open / close]
    D --> E[Blobs]
    E --> F[Area filter]
    F --> G[Shape test]
    G --> H[Ranking]
```

1. Shrink (optional). With `processing_scale` below 1 the picture is reduced
   by area averaging. JPEG files are decoded directly at 1/2, 1/4 or 1/8 size,
   which saves most of the decoding time.
2. HSV mask. A pixel counts as foreground when its hue, saturation and value
   fall inside one of the configured ranges.
3. Open / close (optional). Morphological opening removes specks; closing
   bridges narrow gaps.
4. Blobs. Connected foreground pixels (8-connected) form a blob. One pass
   gives each blob's pixel count, bounding box and centroid.
5. Area filter. Blobs smaller than `min_area_px` are noise. Of the rest, only
   the `max_candidates` largest go on to the shape test.
6. Shape test. Inside the blob's bounding box only, the outer contour is
   traced, holes are filled to get the silhouette, the shape model is fitted
   and the blob is scored (next section). A blob that fails gets a
   `reject_reason`.
7. Large blobs. A blob that fails the shape test but has at least
   `large_area_px` pixels is reported anyway, as `kLargeBlob`. A target right
   in front of the camera is usually cut by the picture border, and you still
   want to know it is there.
8. Ranking. Large blobs come first, then the rest by score (or by area). As in
   YOLO, a detection whose box lies mostly inside a better one is dropped as a
   `duplicate`. The first `max_results` are returned; the others are marked
   `ranked_out`.

Positions, boxes and areas in the result are always in pixels of the original
picture, whatever `processing_scale` was.

## Shapes and scores

For the geometric shapes, the score is the intersection over union (IoU) of
the blob silhouette and the fitted model drawn as pixels: 1.0 means a perfect
match, 0 means no overlap. The silhouette has its holes filled, so a
highlight, printed text or a stripe inside the object does not lower the
score. The model is grown by half a pixel, because a contour runs through the
centers of the edge pixels; without this, small objects would score low even
when their shape is perfect.

| Shape (`type`) | Model | Other rules | Default `min_score` |
| --- | --- | --- | --- |
| `any` | none; color only | aspect ratio | 0 |
| `circle` | circle with the center and area of a least-squares ellipse | aspect ratio at most 1.5 | 0.88 |
| `ellipse` | least-squares ellipse (`cv::fitEllipse`) | aspect ratio at most 3 | 0.88 |
| `triangle` | smallest enclosing triangle | every corner 10 to 160 degrees | 0.80 |
| `rectangle` | smallest rotated rectangle | aspect ratio (set 1 to 1.2 for squares) | 0.85 |
| `polygon` | convex polygon with `polygon_vertices` corners | every corner 20 to 170 degrees; must fit at least 0.03 better than one corner fewer | 0.85 |
| `color_cone` | smallest enclosing triangle, point up | corners 10 to 92 degrees; base tilted at most 25 degrees | 0.75 |
| `template` | none; Hu moments compared with a reference | aspect ratio | 0.80 |

Why these numbers:

- The best IoU a square can reach against any circle is 0.838, and the same
  holds for a rectangle against any ellipse. A clean disk 20 px or more
  across scores above 0.95. The threshold of 0.88 sits between the two.
- For `polygon`, the corners first come from simplifying the convex hull.
  Those points sit on the rounded tips of real corners and would cut them
  off, so each corner is then moved to where straight lines fitted to its
  two sides meet. Without the "one corner fewer" rule, adding corners would
  always fit better, and a triangle with a rounded tip would pass as a
  quadrilateral.
- `color_cone` merges the orange bands of a traffic cone that its white
  stripes cut apart (`merge_stacked_blobs`). Two bands are merged when they
  overlap horizontally, the lower one is not narrower, and the gap between
  them is at most `max_stack_gap` times the shorter band. These rules are
  ratios, so they work whether the cone is near or far, which a fixed-size
  closing would not.
- `template` scores `1 / (1 + d)`, where `d` is the I1 distance of
  `cv::matchShapes`. The same shape rotated and rescaled scores about 0.9 to
  0.99. Hu moments are not very selective, though: in
  `samples/arrow_scene.jpg` a blue rectangle still scores 0.87 against the
  arrow. Raise `min_score` when unrelated shapes of the same color are around.
- The aspect ratio is the long side divided by the short side of the smallest
  rotated rectangle around the blob.

## Choosing parameters

Start from the shape you want with
`ShapeParams::defaults_for(shape)` (or `--shape` on the command line), then
work through these questions:

What color is the target in my pictures? Use `opencia_cli pick` and click the
target in light and in shade. The picker suggests the smallest range that
covers all clicks, with a margin of 5 for hue and 30 for saturation and value.
Hue is circular: a range like `h_min: 170, h_max: 8` wraps through zero, which
is what red needs. Without a display, `example_hsv_from_region` does the same
from a point you name.

How big is the target? Set `min_area_px` below the smallest size you care
about (in pixels of the full picture). If targets are larger than about
40 px, set `processing_scale` to 0.5. This reduces the pixel count by about 75%. Measure the speedup on your hardware.

How strict should the shape be? Run `opencia_cli tune` and click on blobs.
Lower `min_score` if real targets score just below it; raise it if wrong
objects get through. Change it in small steps, 0.02 or so.

Can the target fill the picture? Then set `large_area_px` to roughly a tenth
of the picture area, so a cut-off target close to the camera is still
reported.

How many targets? Set `max_results`. For several identical markers,
`rank_by: area` keeps the order stable from frame to frame.

Save the result with `--out` or `save_params()` and load it on the robot with
`load_params()`.

## Parameter reference

Parameter files can be YAML, JSON or XML. Keys you leave out keep their
defaults; for the `shape` section the defaults are those of its `type`. The
files in [`config/`](../config/) are commented examples.

| Key | Default | Meaning |
| --- | --- | --- |
| `processing_scale` | 1.0 | Analyze at this scale (0 < scale <= 1). |
| `min_area_px` | 50 | Smaller blobs are ignored as noise. |
| `large_area_px` | 0 (off) | Report blobs at least this large even if their shape fails. |
| `max_candidates` | 10 | Shape-test only this many of the largest blobs. |
| `max_results` | 1 | Number of detections returned. |
| `rank_by` | `score` | Order of the results: `score` or `area`. |
| `max_box_overlap` | 0.5 | Duplicate removal: the share of a box that may lie inside a better one (1 turns it off). |
| `color.ranges` | red | List of `{h_min, h_max, s_min, s_max, v_min, v_max}`, or `{preset: orange}`. A pixel matching any range counts. |
| `color.open_kernel_px` | 0 | Size of the opening that removes specks. |
| `color.close_kernel_px` | 0 | Size of the closing that bridges gaps. |
| `shape.type` | `ellipse` | `any`, `circle`, `ellipse`, `triangle`, `rectangle`, `polygon`, `color_cone` or `template`. |
| `shape.min_score` | 0.88 | Lowest accepted score. |
| `shape.min_aspect_ratio`, `max_aspect_ratio` | 1, 3 | Accepted elongation. |
| `shape.min_angle_deg`, `max_angle_deg` | 10, 170 | Accepted corner angles (triangle, polygon, cone). |
| `shape.max_tilt_deg` | 25 | Cone only: how far the base may tilt. |
| `shape.merge_stacked_blobs` | 1 | `true` / `false` or 1 / 0. Cone only: join the bands split by white stripes. |
| `shape.max_stack_gap` | 1.0 | Cone only: largest gap between bands, relative to the shorter band. |
| `shape.polygon_vertices` | 6 | Polygon only: number of corners. |
| `shape.template_hu_moments` | empty | Template only: seven reference values from `opencia_cli hu`. |
| `shape.hu_method` | `i1` | Template only: `i1`, `i2` or `i3`, as in `cv::matchShapes`. |
| `debug.log_level` | `warn` | See the next section. |
| `debug.output_dir` | empty | Where debug pictures go; created if missing. Empty means next to the input file. |

HSV values use OpenCV's 8-bit scale: hue 0 to 179 (degrees divided by two),
saturation and value 0 to 255. Areas and kernel sizes are in pixels of the
full picture. Color presets are `red`, `orange`, `yellow`, `green`, `blue`
and `white`; treat them as starting points only.

## Logging and debug pictures

A single setting, `debug.log_level`, controls both what is printed and which
debug pictures are written:

| Level | Printed | Pictures written |
| --- | --- | --- |
| `off`, `error`, `warn` | errors, warnings | none |
| `info` | one summary line per picture | none |
| `debug` | every candidate with its score and reject reason, time per stage | `<name>_opencia.jpg`, the annotated picture |
| `trace` | also solidity, circularity and Hu moments | also `<name>_mask.png` and one `<name>_cand<label>_<reason>.png` per candidate |

Keep the level at `warn` on the robot: `debug` writes a JPEG for every frame.

Messages go to standard error by default. Inside a ROS 2 node, forward them to
the node's logger:

```cpp
opencia::set_log_sink([logger = node->get_logger()](opencia::LogLevel level,
                                                    const std::string& text) {
    if (level <= opencia::LogLevel::kWarn) {
        RCLCPP_WARN(logger, "%s", text.c_str());
    } else {
        RCLCPP_INFO(logger, "%s", text.c_str());
    }
});
```

To draw results yourself, call `opencia::annotate(image, result)`. It returns
a copy with boxes and labels like `#1 ellipse 97.9% (330, 540)`, and it also
works on a shrunk copy of the picture. Labels are placed so they never
overlap; when there is no room, labels of rejected candidates are left out.

## Speed

The original openCIA (`openCIA::DetectObject`) and this version were run on
the same JPEG files and the same task: find up to four red ellipses among 300
red specks and a red box. Each number is the median of 15 runs on one x86-64
machine (4 cores), file decoding included.

| Picture | Original, default (saves debug pictures) | Original, debug pictures off | Now, scale 1.0 | Now, scale 0.5 | Now, scale 0.25 |
| --- | --- | --- | --- | --- | --- |
| 2304 x 1296 | 74.2 ms | 54.0 ms | 30.5 ms | 13.4 ms | 9.0 ms |
| 4608 x 2592 | 290.0 ms | 216.8 ms | 122.1 ms | 49.8 ms | 33.6 ms |

Every run found the same four ellipses. At full scale the gain comes from
working inside each blob's box instead of the whole picture, and from not
writing pictures by default. Measure your own hardware with
`opencia_cli bench`; a Raspberry Pi Zero 2 W has not been measured yet.

To make it faster:

- Lower `processing_scale` when targets are large. On a small board this is
  the biggest saving, because JPEG files are then decoded at reduced size.
- Create one `Detector` per camera and keep it.
- Lower `max_candidates` if the scene is full of blobs of the target color.

## Camera geometry

`opencia/geometry.hpp` turns pixel positions into angles and distances.
`CameraModel` supports ordinary (pinhole, `r = f tan θ`) and fisheye
(equidistant, `r = f θ`) lenses without distortion terms.

| Function | Use |
| --- | --- |
| `CameraModel::from_field_of_view(size, fov, projection)` | build a model from the horizontal field of view |
| `camera.horizontal_angle(pixel)` | heading to a target, positive to the right |
| `camera.vertical_angle(pixel)` | elevation of a target, positive upward |
| `estimate_range_from_width(width_px, real_width, camera)` | distance to an object of known width |
| `estimate_altitude_from_markers(markers, side, camera)` | height of a downward camera above markers on the corners of a polygon with equal sides |

The altitude estimate sorts the markers around their center, computes one
height per edge and returns the median, so one bad marker does not spoil the
result. `example_marker_altitude` shows it on a picture rendered at 3.0 m;
the estimate is 2.999 m.

## Known limits

These were seen on real photos and on the samples:

- Small objects score lower. In a blob 10 px across, one pixel of outline is a
  large part of the area: playing-card diamonds 10 x 14 px scored 0.74 to 0.80,
  and 0.92 to 0.94 at four times the size. Lower `min_score` or analyze at a
  higher resolution.
- Color cannot follow deep shadow. The shaded side of an orange is a dull
  brown-gray, so only the lit part becomes the blob. Choose the HSV range on
  pictures taken in the real light.
- Shapes close to each other are hard to tell apart. A regular octagon scores
  0.96 as a circle; use `polygon` with eight corners if the difference
  matters. Hu-moment templates are only moderately selective (see
  [Shapes and scores](#shapes-and-scores)).
- A grayscale picture has no color, so only ranges that accept any hue and a
  low saturation (black, gray or white objects) can match anything in it.

## Building on each platform

| Platform | OpenCV | Notes |
| --- | --- | --- |
| Ubuntu 24.04, Raspberry Pi OS Bookworm | `sudo apt install libopencv-dev` (4.6.0) | On a Pi Zero 2 W (512 MB) build with `-j2`. |
| macOS | `brew install opencv` | |
| Windows | vcpkg `opencv4`, or the official release with `-DOpenCV_DIR=C:/opencv/build` | `cmake --build build --config Release`, then `ctest --test-dir build -C Release`. |
| OpenCV 5.x built from source | `-DOpenCV_DIR=<prefix>/lib/cmake/opencv5` | OpenCV 5 moved the shape functions into the new `geometry` module; openCIA links it automatically. |

CMake options:

| Option | Default | Meaning |
| --- | --- | --- |
| `OPENCIA_BUILD_TOOLS` | on when top-level | `opencia_cli` and the sample generator |
| `OPENCIA_BUILD_EXAMPLES` | on when top-level | programs in `examples/` |
| `OPENCIA_BUILD_TESTS` | on when top-level | unit tests and the sample check |
| `OPENCIA_INSTALL` | on when top-level | install rules and the CMake package |
| `OPENCIA_BUILD_GUI` | on | `opencia::gui`, when OpenCV has highgui |
| `OPENCIA_WITH_VIDEOIO` | on | OpenCV camera fallback for `capture_still()` |

A top-level build starts in this repository. When you use `add_subdirectory`,
the tools, examples, tests and install rules default to off.

The library has been tested on Linux with OpenCV 4.6.0 and 5.0.0.
[CI](../.github/workflows/ci.yml) targets Ubuntu, macOS and Windows.
On Windows, add the OpenCV `bin` directory to `PATH` so the runtime can find the DLLs.

## Migrating from the original openCIA

openCIA 1.0.0 replaces the legacy API. Use this table to update existing code.

| Original | Now |
| --- | --- |
| `openCIA::DetectObject(result, param)` | `opencia::Detector(params).detect_file(path)` |
| `shape_t::QUAD_ELLIPSE` | `Shape::kEllipse` with `max_results = 4` (see `config/red_ellipses.yaml`) |
| `COLORCONE`, `RECTANGLE`, `CIRCLE`, `ELSE` | `kColorCone`, `kRectangle`, `kCircle`, `kTemplate`, now all implemented |
| `bigsize_threshold`, `openCIA_object_case_t::BIG` | `large_area_px`, `DetectionKind::kLargeBlob` |
| `size_min`, `num_max`, `max_ar` | `min_area_px`, `max_candidates`, `shape.max_aspect_ratio` |
| `min_accuracy`, `max_accuracy` (area ratio) | `shape.min_score` (IoU) |
| `resized_img_width`, `resized_img_hegiht` | `processing_scale` (keeps the aspect ratio) |
| `savemask`, `saveresultmask`, `saveeliminatedobject`, `outputdebugcomment` | `debug.log_level` |
| `object_result.x`, `y` | `Detection::offset_px`; the pixel position is `centroid_px` |
| `GetValue` | `mean_brightness(image)` |
| `GetHuMoments` | `compute_hu_moments(mask)` or `opencia_cli hu` |
| `TakePicture` | `capture_still(path)` |
| `PickupHSV` | `run_hsv_picker()`, `opencia_cli pick`, `examples/pick_hsv.cpp` |
| `PickupObjectStatus` | `run_detection_tuner()`, `opencia_cli tune`, `examples/tune_detector.cpp` |
| `CalculateAltitudeFromImage` | `estimate_altitude_from_markers()`, `examples/marker_altitude.cpp` |

The scores are not the same as the old accuracy values. The old area ratio
accepted shapes that the IoU rejects (a rectangle passed as an ellipse), so
retune `min_score` instead of copying old thresholds.

The rewrite fixes the following issues in the legacy implementation.

- Blob labels were stored in an 8-bit integer, so blob number 256 and above
  wrapped around. With 400 specks above a marker, the old code found nothing.
- The `ELLIPSE` path reported one object but never filled `object_results`.
- The error code -1 was stored in an unsigned 8-bit value, and
  `CalculateAltitudeFromImage` received its result variable by value, so the
  result was lost.
- `PickupObjectStatus` stored x as y, and one large-object path read the
  statistics of the wrong blob.
- `GetHuMoments` and `GetSizeAccuracy` returned nothing.
- `TakePicture` passed the file name to a shell without quotes, and `M_PI`
  stopped the build on Windows.
