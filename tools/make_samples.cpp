// Generates the pictures in samples/. They are synthetic but photo-like (textured ground,
// uneven light, shading, soft edges, clutter, JPEG compression), using only OpenCV
// drawing operations and a seeded random number generator.
//
//   opencia_make_samples <output folder>
#include <cmath>
#include <cstdio>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <string>
#include <vector>

#include "opencia/common.hpp"

namespace {

using Polygon = std::vector<cv::Point2d>;

// Shapes are drawn at kSuper times the output size and shrunk, which gives soft edges.
constexpr int kSuper = 4;

// Ground texture: coarse blotches plus fine grain, lit more strongly on one side.
cv::Mat make_ground(cv::Size size, const cv::Scalar& base, double light_slope, cv::RNG& rng) {
    cv::Mat coarse(size.height / 24 + 2, size.width / 24 + 2, CV_32FC1);
    // Explicit scalars: OpenCV 5.0.0 reads uninitialized memory with plain numbers.
    rng.fill(coarse, cv::RNG::NORMAL, cv::Scalar::all(0), cv::Scalar::all(1));
    cv::resize(coarse, coarse, size, 0, 0, cv::INTER_CUBIC);
    cv::Mat fine(size, CV_32FC1);
    rng.fill(fine, cv::RNG::NORMAL, cv::Scalar::all(0), cv::Scalar::all(1));
    cv::Mat image(size, CV_8UC3);
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            const double light = 0.85 + light_slope * (static_cast<double>(x) / size.width - 0.5) +
                                 0.12 * (1.0 - static_cast<double>(y) / size.height);
            const double grain = 9.0 * coarse.at<float>(y, x) + 5.0 * fine.at<float>(y, x);
            cv::Vec3b& pixel = image.at<cv::Vec3b>(y, x);
            for (int c = 0; c < 3; ++c) {
                pixel[c] = cv::saturate_cast<uchar>(base[c] * light + grain);
            }
        }
    }
    return image;
}

// Paint `color` through an anti-aliased mask. `shade` darkens the side facing away from
// the light (light from the upper left), so flat colored objects look round.
// Bounding box of the non-zero pixels, using core functions only: cv::boundingRect moved
// to the geometry module in OpenCV 5.
cv::Rect nonzero_box(const cv::Mat& mask) {
    cv::Mat columns;
    cv::Mat rows;
    cv::reduce(mask, columns, 0, cv::REDUCE_MAX);
    cv::reduce(mask, rows, 1, cv::REDUCE_MAX);
    const auto span = [](const cv::Mat& line, int length, int& first, int& last) {
        first = -1;
        last = -1;
        for (int i = 0; i < length; ++i) {
            if (line.data[i] != 0) {
                first = first < 0 ? i : first;
                last = i;
            }
        }
    };
    int x0 = 0;
    int x1 = 0;
    int y0 = 0;
    int y1 = 0;
    span(columns, mask.cols, x0, x1);
    span(rows.reshape(1, 1), mask.rows, y0, y1);
    return x0 < 0 ? cv::Rect() : cv::Rect(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

void paint(cv::Mat& image, const cv::Mat& mask, const cv::Scalar& color, double shade) {
    const cv::Rect box = nonzero_box(mask);
    for (int y = box.y; y < box.y + box.height; ++y) {
        for (int x = box.x; x < box.x + box.width; ++x) {
            const int alpha = mask.at<uchar>(y, x);
            if (alpha == 0) {
                continue;
            }
            const double u = (x - box.x) / std::max(1.0, static_cast<double>(box.width));
            const double v = (y - box.y) / std::max(1.0, static_cast<double>(box.height));
            const double light = 1.0 - shade * (0.6 * u + 0.4 * v);
            cv::Vec3b& pixel = image.at<cv::Vec3b>(y, x);
            for (int c = 0; c < 3; ++c) {
                const double target = color[c] * light;
                pixel[c] =
                    cv::saturate_cast<uchar>((target * alpha + pixel[c] * (255 - alpha)) / 255);
            }
        }
    }
}

std::vector<cv::Point> to_super(const Polygon& polygon) {
    std::vector<cv::Point> points;
    for (const cv::Point2d& p : polygon) {
        points.emplace_back(cvRound(p.x * kSuper), cvRound(p.y * kSuper));
    }
    return points;
}

// Anti-aliased mask of a polygon or ellipse at output size.
cv::Mat polygon_mask(cv::Size size, const Polygon& polygon) {
    cv::Mat big(size * kSuper, CV_8UC1, cv::Scalar(0));
    cv::fillPoly(big, std::vector<std::vector<cv::Point>>{to_super(polygon)}, cv::Scalar(255));
    cv::Mat mask;
    cv::resize(big, mask, size, 0, 0, cv::INTER_AREA);
    return mask;
}

cv::Mat ellipse_mask(cv::Size size, cv::Point2d center, cv::Size2d axes, double angle_deg) {
    Polygon outline;
    const double angle = angle_deg * opencia::kPi / 180.0;
    for (int i = 0; i < 180; ++i) {
        const double t = 2.0 * opencia::kPi * i / 180.0;
        const double x = axes.width * std::cos(t);
        const double y = axes.height * std::sin(t);
        outline.emplace_back(center.x + x * std::cos(angle) - y * std::sin(angle),
                             center.y + x * std::sin(angle) + y * std::cos(angle));
    }
    return polygon_mask(size, outline);
}

Polygon regular_polygon(cv::Point2d center, double radius, int corners, double rotation_deg) {
    Polygon polygon;
    for (int i = 0; i < corners; ++i) {
        const double t = (rotation_deg + 360.0 * i / corners) * opencia::kPi / 180.0;
        polygon.emplace_back(center.x + radius * std::cos(t), center.y + radius * std::sin(t));
    }
    return polygon;
}

Polygon transform(const Polygon& shape, cv::Point2d center, double scale, double angle_deg) {
    const double a = angle_deg * opencia::kPi / 180.0;
    Polygon out;
    for (const cv::Point2d& p : shape) {
        out.emplace_back(center.x + scale * (p.x * std::cos(a) - p.y * std::sin(a)),
                         center.y + scale * (p.x * std::sin(a) + p.y * std::cos(a)));
    }
    return out;
}

void finish(cv::Mat& image) {
    cv::GaussianBlur(image, image, {3, 3}, 0.6);
}

bool save(const std::string& folder, const std::string& name, const cv::Mat& image) {
    const std::string path = folder + "/" + name;
    std::vector<int> options;
    if (name.size() > 4 && name.substr(name.size() - 4) == ".jpg") {
        options = {cv::IMWRITE_JPEG_QUALITY, 88};
    }
    const bool ok = cv::imwrite(path, image, options);
    std::printf("%s %s\n", ok ? "wrote" : "FAILED", path.c_str());
    return ok;
}

// Four red markers on grass, seen at an angle (so they look like ellipses), with red
// clutter: a red box and a scatter of small red flowers.
cv::Mat red_markers(cv::RNG& rng) {
    const cv::Size size(1280, 720);
    cv::Mat image = make_ground(size, cv::Scalar(55, 120, 85), 0.25, rng);
    const cv::Scalar red(35, 30, 215);
    const cv::Point2d centers[] = {{360, 240}, {930, 255}, {330, 540}, {960, 560}};
    const cv::Size2d axes[] = {{48, 30}, {46, 29}, {62, 40}, {64, 41}};
    for (int i = 0; i < 4; ++i) {
        paint(image, ellipse_mask(size, centers[i], axes[i], 4.0 - 3.0 * i), red, 0.35);
    }
    paint(image, polygon_mask(size, {{600, 380}, {720, 372}, {724, 430}, {604, 438}}),
          cv::Scalar(40, 40, 190), 0.3);
    for (int i = 0; i < 160; ++i) {
        // Fix the RNG order across compilers. Function arguments have no fixed order.
        const int y = rng.uniform(0, size.height);
        const int x = rng.uniform(0, size.width);
        const cv::Point2d p(x, y);
        paint(image, ellipse_mask(size, p, {rng.uniform(1.0, 3.5), rng.uniform(1.0, 3.0)}, 0),
              cv::Scalar(45, 40, 200), 0.0);
    }
    finish(image);
    return image;
}

// Traffic cone with two white reflective bands and a black base on asphalt; a smaller cone
// farther away; an orange ball as clutter.
void draw_cone(cv::Mat& image, cv::Point2d base, double height) {
    const cv::Size size = image.size();
    const cv::Scalar orange(20, 105, 240);
    const cv::Scalar white(235, 235, 235);
    const double half_base = 0.24 * height;
    const double half_top = 0.035 * height;
    paint(image,
          polygon_mask(size, {{base.x - half_base * 1.35, base.y + 0.03 * height},
                              {base.x + half_base * 1.35, base.y + 0.03 * height},
                              {base.x + half_base * 1.35, base.y - 0.03 * height},
                              {base.x - half_base * 1.35, base.y - 0.03 * height}}),
          cv::Scalar(40, 40, 40), 0.2);
    const auto width_at = [&](double level) { return half_base + (half_top - half_base) * level; };
    paint(image,
          polygon_mask(size, {{base.x - half_base, base.y - 0.03 * height},
                              {base.x + half_base, base.y - 0.03 * height},
                              {base.x + half_top, base.y - height},
                              {base.x - half_top, base.y - height}}),
          orange, 0.4);
    for (const double level : {0.30, 0.58}) {
        const double low = level;
        const double high = level + 0.11;
        paint(image,
              polygon_mask(size, {{base.x - width_at(low), base.y - low * height},
                                  {base.x + width_at(low), base.y - low * height},
                                  {base.x + width_at(high), base.y - high * height},
                                  {base.x - width_at(high), base.y - high * height}}),
              white, 0.3);
    }
}

cv::Mat orange_cone(cv::RNG& rng) {
    const cv::Size size(1280, 720);
    cv::Mat image = make_ground(size, cv::Scalar(105, 105, 110), 0.2, rng);
    draw_cone(image, {560, 650}, 470);
    draw_cone(image, {1060, 420}, 150);
    paint(image, ellipse_mask(size, {230, 560}, {55, 55}, 0), cv::Scalar(25, 120, 245), 0.5);
    finish(image);
    return image;
}

// One of each shape in several colors on a sheet of paper, for trying every --shape.
cv::Mat shapes(cv::RNG& rng) {
    const cv::Size size(1280, 720);
    cv::Mat image = make_ground(size, cv::Scalar(225, 228, 230), 0.15, rng);
    const cv::Scalar red(40, 35, 210);
    const cv::Scalar blue(190, 110, 30);
    const cv::Scalar green(60, 160, 40);
    const cv::Scalar yellow(30, 200, 235);
    paint(image, ellipse_mask(size, {170, 170}, {95, 95}, 0), red, 0.25);    // circle
    paint(image, ellipse_mask(size, {470, 170}, {130, 70}, 20), red, 0.25);  // ellipse
    paint(image, polygon_mask(size, regular_polygon({800, 185}, 110, 3, -90)), blue, 0.2);
    paint(image, polygon_mask(size, regular_polygon({1110, 175}, 120, 4, 45)), blue, 0.2);
    paint(image,
          polygon_mask(size, transform({{-150, -60}, {150, -60}, {150, 60}, {-150, 60}}, {220, 520},
                                       1.0, -15)),
          green, 0.2);  // rectangle
    paint(image, polygon_mask(size, regular_polygon({560, 520}, 115, 6, 0)), green, 0.2);
    paint(image, polygon_mask(size, regular_polygon({880, 520}, 115, 8, 22.5)), red, 0.2);
    Polygon star;
    for (int i = 0; i < 10; ++i) {
        const double t = (-90.0 + 36.0 * i) * opencia::kPi / 180.0;
        const double r = i % 2 == 0 ? 115.0 : 48.0;
        star.emplace_back(1140 + r * std::cos(t), 530 + r * std::sin(t));
    }
    paint(image, polygon_mask(size, star), yellow, 0.2);
    finish(image);
    return image;
}

// An arrow: the reference picture for --shape template, and a scene where it appears
// rotated and smaller among other blue things.
const Polygon kArrow = {{-1.0, -0.25}, {0.25, -0.25}, {0.25, -0.6}, {1.0, 0.0},
                        {0.25, 0.6},   {0.25, 0.25},  {-1.0, 0.25}};

cv::Mat arrow_reference() {
    const cv::Size size(400, 400);
    cv::Mat image(size, CV_8UC3, cv::Scalar(255, 255, 255));
    paint(image, polygon_mask(size, transform(kArrow, {200, 200}, 160, 0)), cv::Scalar(0, 0, 0),
          0.0);
    return image;
}

cv::Mat arrow_scene(cv::RNG& rng) {
    const cv::Size size(1280, 720);
    cv::Mat image = make_ground(size, cv::Scalar(200, 205, 210), 0.2, rng);
    const cv::Scalar blue(185, 105, 25);
    paint(image, polygon_mask(size, transform(kArrow, {420, 330}, 120, 35)), blue, 0.25);
    paint(image, ellipse_mask(size, {900, 230}, {90, 90}, 0), blue, 0.25);
    paint(image,
          polygon_mask(size, transform({{-1, -0.35}, {1, -0.35}, {1, 0.35}, {-1, 0.35}}, {930, 540},
                                       140, 10)),
          blue, 0.25);
    finish(image);
    return image;
}

// Four red markers at the corners of a 0.85 m square, photographed straight down from
// 3.0 m with a pinhole camera of 90 degrees horizontal field of view (f = 640 px).
cv::Mat markers_from_above(cv::RNG& rng) {
    const cv::Size size(1280, 960);
    cv::Mat image = make_ground(size, cv::Scalar(60, 115, 140), 0.2, rng);
    const double f = 640.0;
    const double altitude = 3.0;
    const cv::Point2d principal(639.5, 479.5);
    const cv::Point2d offset(0.30, -0.20);
    const double half = 0.425;
    const double marker_radius = 0.10;
    for (const cv::Point2d corner : {cv::Point2d(-half, -half), cv::Point2d(half, -half),
                                     cv::Point2d(half, half), cv::Point2d(-half, half)}) {
        const cv::Point2d ground = corner + offset;
        const cv::Point2d pixel = principal + ground * (f / altitude);
        const double radius = marker_radius * f / altitude;
        paint(image, ellipse_mask(size, pixel, {radius, radius}, 0), cv::Scalar(35, 30, 215), 0.2);
    }
    finish(image);
    return image;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: opencia_make_samples <output folder>\n");
        return 2;
    }
    const std::string folder = argv[1];
    cv::RNG rng(20261107);
    bool ok = true;
    ok &= save(folder, "red_markers.jpg", red_markers(rng));
    ok &= save(folder, "orange_cone.jpg", orange_cone(rng));
    ok &= save(folder, "shapes.jpg", shapes(rng));
    ok &= save(folder, "arrow_reference.png", arrow_reference());
    ok &= save(folder, "arrow_scene.jpg", arrow_scene(rng));
    ok &= save(folder, "markers_from_above.jpg", markers_from_above(rng));
    return ok ? 0 : 1;
}
