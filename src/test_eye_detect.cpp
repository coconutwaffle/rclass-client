#include "detect_eyes.hpp"
#include <opencv2/opencv.hpp>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    using namespace std;

    if (argc < 2) {
        cout << "Usage: " << argv[0] << " <mode>\n";
        cout << "  mode = camera | external\n";
        return 0;
    }

    string mode = argv[1];

    // === 설정 ===
    EyesDetector::Settings cfg;
    cfg.realtime_log = true;
    cfg.use_camera = (mode == "camera");

    try {
        EyesDetector det(cfg);

        if (cfg.use_camera) {
            // ===== 카메라 모드 =====
            cout << "[INFO] Running in CAMERA mode\n";
            json result = det.run();
            EyesDetector::print_result(result);

        } else {
            // ===== 외부 프레임 주입 모드 =====
            cout << "[INFO] Running in EXTERNAL mode\n";
            cv::VideoCapture cap(0);
            if (!cap.isOpened()) {
                cerr << "Failed to open camera for external mode.\n";
                return -1;
            }

            det.start();

            cv::Mat frame;
            int frame_count = 0;
            while (cap.read(frame) && frame_count < 100) {  // 예: 100프레임만 처리
                det.onframe(frame);
                frame_count++;
            }

            json result = det.end();
            EyesDetector::print_result(result);
        }

    } catch (const std::exception& e) {
        cerr << "[FATAL] " << e.what() << endl;
        return -1;
    }

    return 0;
}
