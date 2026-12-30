#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "opencia/opencia.hpp"

namespace py = pybind11;

PYBIND11_MODULE(opencia, m) {
    using namespace opencia;
    m.attr("__version__") = kVersionString;
    py::class_<Detection>(m, "Detection")
        .def_readonly("score", &Detection::score)
        .def_property_readonly("shape", [](const Detection& d) { return to_string(d.shape); })
        .def_property_readonly("centroid", [](const Detection& d) {
            return py::make_tuple(d.centroid_px.x, d.centroid_px.y);
        });
    py::class_<Detector>(m, "Detector")
        .def(py::init([](const std::string& config) {
                 DetectorParams params;
                 std::string error;
                 if (!config.empty() && load_params(config, params, &error) != Status::kOk) {
                     throw py::value_error(error);
                 }
                 error = params.validate();
                 if (!error.empty()) {
                     throw py::value_error(error);
                 }
                 return std::make_unique<Detector>(params);
             }),
             py::arg("config") = "")
        .def(
            "detect_file",
            [](Detector& detector, const std::string& path) {
                auto result = detector.detect_file(path);
                if (!result.ok()) {
                    throw std::runtime_error(result.message);
                }
                return std::move(result.detections);
            },
            py::arg("path"), "Return accepted detections in original image coordinates.");
}
