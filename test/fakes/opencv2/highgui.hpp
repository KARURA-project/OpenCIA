// Scripted stand-in for OpenCV HighGUI. Only opencia_tools_test sees this header; it lets
// the real src/gui.cpp run without a display. Each waitKey() call runs one scripted step.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <opencv2/core.hpp>
#include <string>
#include <utility>

namespace cv {

using MouseCallback = void (*)(int event, int x, int y, int flags, void* userdata);
using TrackbarCallback = void (*)(int position, void* userdata);

enum { WINDOW_AUTOSIZE = 1 };
enum { WND_PROP_VISIBLE = 4 };
enum { EVENT_MOUSEMOVE = 0, EVENT_LBUTTONDOWN = 1, EVENT_RBUTTONDOWN = 2 };

}  // namespace cv

namespace fake_gui {

struct State {
    std::deque<std::function<int()>> steps;  // Each returns a key code, or -1 for none.
    std::map<std::string, cv::Mat> windows;  // Last image per open window.
    std::map<std::string, int> trackbars;
    cv::MouseCallback mouse = nullptr;
    void* mouse_data = nullptr;
    bool visible = true;

    void click(int event, int x, int y) const {
        mouse(event, x, y, 0, mouse_data);
    }
};

inline State& state() {
    static State instance;
    return instance;
}

inline void script(std::deque<std::function<int()>> steps) {
    state() = State();
    state().steps = std::move(steps);
}

inline std::function<int()> key(int code) {
    return [code] { return code; };
}

}  // namespace fake_gui

namespace cv {

inline void namedWindow(const std::string& name, int) {
    fake_gui::state().windows[name];
}
inline void moveWindow(const std::string&, int, int) {}
inline void destroyWindow(const std::string& name) {
    fake_gui::state().windows.erase(name);
}
inline void imshow(const std::string& name, const Mat& image) {
    fake_gui::state().windows[name] = image.clone();
}
inline double getWindowProperty(const std::string&, int) {
    return fake_gui::state().visible ? 1.0 : 0.0;
}
inline void setMouseCallback(const std::string&, MouseCallback callback, void* userdata) {
    fake_gui::state().mouse = callback;
    fake_gui::state().mouse_data = userdata;
}
inline int createTrackbar(const std::string& name, const std::string&, int*, int,
                          TrackbarCallback = nullptr, void* = nullptr) {
    fake_gui::state().trackbars[name] = 0;
    return 1;
}
inline void setTrackbarPos(const std::string& name, const std::string&, int position) {
    fake_gui::state().trackbars[name] = position;
}
inline int getTrackbarPos(const std::string& name, const std::string&) {
    return fake_gui::state().trackbars.at(name);
}
inline int waitKey(int) {
    auto& steps = fake_gui::state().steps;
    if (steps.empty()) {
        return 27;  // A script that ends early must not hang the test.
    }
    const std::function<int()> step = steps.front();
    steps.pop_front();
    return step();
}

}  // namespace cv
