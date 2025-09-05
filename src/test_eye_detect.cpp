#include "detect_eyes.hpp"
#include <opencv2/opencv.hpp>
#include <iostream>
#include <string>
#include <csignal>
#include <atomic>
#include <thread>
#include <chrono>
#include <windows.h>

using Clock = std::chrono::steady_clock;

static std::atomic<bool> g_stop{false};
static void on_sigint(int) { g_stop.store(true, std::memory_order_relaxed); }

static bool camera_should_be_on(double sec) {
    // 0~6: OFF, 6~12: ON, 12~18: OFF, 18~∞: ON
    if (sec < 6.0) return false;
    if (sec < 12.0) return true;
    if (sec < 18.0) return false;
    return true;
}

int main(int argc, char** argv) {
    using namespace std;
    std::signal(SIGINT, on_sigint);

    try {
        // === 설정 ===
        EyesDetector::Settings cfg;
        cfg.realtime_log = true;
        cfg.callback = [](const json& ev) {
            std::cout << "[CALLBACK] " << ev.dump() << std::endl;
        };

        EyesDetector det(cfg);
        det.start();

        cv::VideoCapture cap;
        bool cap_opened = false;

        const auto t0 = Clock::now();
        cv::Mat frame;

        // --- 스냅샷 간격 (초) ---
        const double snapshot_interval = 5.0;  
        double next_snapshot = snapshot_interval;

        while (!g_stop.load(std::memory_order_relaxed)) {
            const auto now = Clock::now();
            const double elapsed_s = std::chrono::duration<double>(now - t0).count();

            // 카메라 ON/OFF 스케줄
            const bool want_on = camera_should_be_on(elapsed_s);
            if (want_on && !cap_opened) {
                cap.open(0);
                if (!cap.isOpened()) {
                    std::cerr << "[WARN] Failed to open camera (will retry)...\n";
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    continue;
                }
                cap_opened = true;
                std::cout << "[INFO] Camera ON at " << elapsed_s << "s\n";
            } else if (!want_on && cap_opened) {
                cap.release();
                cap_opened = false;
                std::cout << "[INFO] Camera OFF at " << elapsed_s << "s\n";
            }

            // 프레임 처리
            if (cap_opened) {
                if (!cap.read(frame)) {
                    std::cerr << "[WARN] Camera read failed.\n";
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }
                det.onframe(frame);
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }

            // --- 주기적 스냅샷 ---
            if (elapsed_s >= next_snapshot) {
                std::cout << "\n========== SNAPSHOT at " 
                          << elapsed_s << "s ==========\n";
                json snap = det.snapshot();
                EyesDetector::print_result(snap);
                next_snapshot += snapshot_interval;  // 다음 스냅샷 예약
            }
        }

        // 종료 후 최종 결과
        json result = det.end();
        EyesDetector::print_result(result);

    } catch (const std::exception& e) {
        std::cerr << "[FATAL] " << e.what() << std::endl;
        return -1;
    }
    return 0;
}
