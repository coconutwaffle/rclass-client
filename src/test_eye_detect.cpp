#include "detect_eyes.hpp"
#include <opencv2/opencv.hpp>
#include <iostream>
#include <string>
#include <csignal>
#include <atomic>

static std::atomic<bool> g_stop{false};
static void on_sigint(int){ g_stop.store(true, std::memory_order_relaxed); }

int main(int argc, char** argv) {
    using namespace std;

    std::signal(SIGINT, on_sigint);

    // === 설정 ===
    EyesDetector::Settings cfg;
    cfg.realtime_log = true;
    cfg.callback = [](const json& ev) {
        std::cout << "[CALLBACK] " << ev.dump() << std::endl;
    };
    try {
        EyesDetector det(cfg);
        det.start();

        cv::VideoCapture cap(0);
        if (!cap.isOpened()) {
            std::cerr << "[FATAL] Failed to open camera.\n";
            return -1;
        }

        cv::Mat frame;
        while (!g_stop.load(std::memory_order_relaxed)) {
            if (!cap.read(frame)) {
                std::cerr << "[WARN] Camera read failed.\n";
                break;
            }
            det.onframe(frame); // 프레임 처리
        }

        json result = det.end();
        EyesDetector::print_result(result);

    } catch (const std::exception& e) {
        std::cerr << "[FATAL] " << e.what() << std::endl;
        return -1;
    }
    return 0;
}
