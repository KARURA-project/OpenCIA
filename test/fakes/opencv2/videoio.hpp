// Scripted stand-in for OpenCV videoio. Only opencia_tools_test sees this header; it lets
// the real capture code in src/io.cpp run without a camera.
#pragma once

#include <map>
#include <opencv2/core.hpp>

namespace fake_camera {

struct State {
    bool opens = true;
    bool throws = false;
    int good_reads = 1000;  // read() fails after this many frames.
    cv::Mat frame;
    // Recorded calls.
    int index = -1;
    int reads = 0;
    std::map<int, double> properties;
};

inline State& state() {
    static State instance;
    return instance;
}

}  // namespace fake_camera

namespace cv {

enum { CAP_PROP_FRAME_WIDTH = 3, CAP_PROP_FRAME_HEIGHT = 4 };

class VideoCapture {
   public:
    explicit VideoCapture(int index) {
        fake_camera::state().index = index;
        if (fake_camera::state().throws) {
            CV_Error(Error::StsError, "fake camera failure");
        }
    }
    bool isOpened() const {
        return fake_camera::state().opens;
    }
    bool set(int property, double value) {
        fake_camera::state().properties[property] = value;
        return true;
    }
    bool read(Mat& frame) {
        auto& camera = fake_camera::state();
        if (camera.reads >= camera.good_reads) {
            return false;
        }
        ++camera.reads;
        camera.frame.copyTo(frame);
        return true;
    }
};

}  // namespace cv
