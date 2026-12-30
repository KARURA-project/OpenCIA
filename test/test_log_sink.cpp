#include <string>
#include <vector>

#include "opencia/common.hpp"

int main(int argc, char** argv) {
    using namespace opencia;
    const bool replace = argc == 2 && std::string(argv[1]) == "replace";
    std::vector<std::string> messages;
    set_log_sink([&](LogLevel level, const std::string& text) {
        messages.push_back(text);
        if (text != "outer") {
            return;
        }
        if (replace) {
            set_log_sink(
                [&](LogLevel, const std::string& msg) { messages.push_back("new:" + msg); });
        }
        log(level, level, "inner");
        // Replacing a sink must not destroy the callback while it still runs.
        messages.push_back("returned");
    });
    log(LogLevel::kInfo, LogLevel::kInfo, "outer");
    log(LogLevel::kInfo, LogLevel::kInfo, "later");
    set_log_sink(nullptr);
    const std::vector<std::string> expected = {"outer", replace ? "new:inner" : "inner", "returned",
                                               replace ? "new:later" : "later"};
    return messages == expected ? 0 : 1;
}
