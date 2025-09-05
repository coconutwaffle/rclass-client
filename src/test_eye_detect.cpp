#include "detect_eyes.hpp"
#include <iostream>

int main(int argc, char** argv) {
    Settings cfg;
    cfg.realtime_log = true;
    cfg.pipe_name = R"(\\.\pipe\blinkpipe)";

    cfg.callback = [](const json& ev) {
        std::cout << "\033[33m[CALLBACK]\033[0m " << ev.dump() << std::endl;
    };
    cfg.realtime_log = true;
    try {
        EyesDetector detector(cfg);
        auto res = detector.run();
        print_result(res);
    } catch (std::exception& e) {
        std::cerr << "Fatal: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
