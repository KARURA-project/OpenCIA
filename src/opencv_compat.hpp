// Internal: OpenCV headers that differ between 4.x and 5.x.
//
// OpenCV 5 moved the 2D shape functions (cv::fitEllipse, cv::minEnclosingTriangle,
// cv::minAreaRect, cv::convexHull, cv::approxPolyDP, cv::contourArea, cv::arcLength,
// cv::moments, cv::HuMoments) from imgproc to the new geometry module. Every source file
// that uses them includes this header instead of choosing itself.
#pragma once

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#if CV_VERSION_MAJOR >= 5
#include <opencv2/geometry.hpp>
#endif

#if CV_VERSION_MAJOR < 4 || (CV_VERSION_MAJOR == 4 && CV_VERSION_MINOR < 6)
#error "openCIA needs OpenCV 4.6.0 or newer"
#endif
