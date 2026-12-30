#include "opencia/opencia.hpp"

using Report = void (*)(void*, const char*, double, double, double);

extern "C" int opencia_detect_v1(const char* path, const char* config, void* context,
                                 Report report) noexcept {
    try {
        opencia::DetectorParams params;
        if (*config && opencia::load_params(config, params) != opencia::Status::kOk) {
            return 1;
        }
        const auto result = opencia::detect_file(path, params);
        if (!result.ok()) {
            return 2;
        }
        for (const auto& d : result.detections) {
            report(context, opencia::to_string(d.shape), d.score, d.centroid_px.x, d.centroid_px.y);
        }
        return 0;
    } catch (...) {
        return 3;
    }
}
