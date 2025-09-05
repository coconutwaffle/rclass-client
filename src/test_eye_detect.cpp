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

    if (argc < 2) {
        cout << "Usage: " << argv[0] << " <mode>\n";
        cout << "  mode = camera | external\n";
        return 0;
    }

    std::signal(SIGINT, on_sigint);

    string mode = argv[1];
    EyesDetector::Settings cfg;
    cfg.realtime_log = true;
    cfg.use_camera = (mode == "camera");

    try {
        EyesDetector det(cfg);

        if (cfg.use_camera) {
            // ===== 내부 캡처 모드: run() 사용, end() 사용 안 함 =====
            std::cout << "[INFO] Running in CAMERA mode\n";
            json result = det.run();            // 내부에서 cap.read() 루프
            EyesDetector::print_result(result); // run() 종료 후 요약 출력
        } else {
            // ===== 외부 주입 모드: start → onframe… → end =====
            std::cout << "[INFO] Running in EXTERNAL mode\n";
            cv::VideoCapture cap(0);
            if (!cap.isOpened()) {
                std::cerr << "[FATAL] Failed to open camera for external mode.\n";
                return -1;
            }

            det.start();

            cv::Mat frame;
            while (!g_stop.load(std::memory_order_relaxed)) {
                if (!cap.read(frame)) {
                    std::cerr << "[WARN] Camera read failed.\n";
                    break;
                }
                det.onframe(frame); // onframe 내부에서 ts 생성
            }

            json result = det.end();            // Ctrl+C 포함, 종료 시 반드시 end()
            EyesDetector::print_result(result);
        }

    } catch (const std::exception& e) {
        std::cerr << "[FATAL] " << e.what() << std::endl;
        return -1;
    }
    return 0;
}
