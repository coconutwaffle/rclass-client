#include "detect_eyes.hpp"
#include <iostream>

int main(int argc, char** argv) {
    Settings cfg;
    cfg.realtime_log = true;
    cfg.pipe_name = R"(\\.\pipe\blinkpipe)";

    // 임계값은 Settings로 조절 가능 (15)
    cfg.block_open_threshold = 0.80;
    cfg.noface_ratio_threshold = 0.80;

    cfg.alert_after_drowsy_s = 3.0;
    cfg.alert_after_noface_s = 3.0;
    cfg.recover_after_drowsy_s = 2.0;
    cfg.recover_after_noface_s = 1.0;

    cfg.callback = [](const json& ev) {
        std::cout << "\033[33m[CALLBACK]\033[0m " << ev.dump() << std::endl;
    };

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
