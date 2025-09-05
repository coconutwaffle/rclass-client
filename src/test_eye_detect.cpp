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

static void start_server_background(const std::string& exe_path) {
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(
            exe_path.c_str(),
            NULL, NULL, NULL, FALSE,
            CREATE_NO_WINDOW, NULL, NULL,
            &si, &pi)) {
        throw std::runtime_error("Failed to start mediapipe_server.exe");
    }

    // --- Job Object 생성 ---
    HANDLE hJob = CreateJobObject(nullptr, nullptr);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
        AssignProcessToJobObject(hJob, pi.hProcess);
        // Job handle은 닫지 않음 → 부모 프로세스가 종료될 때 자동으로 자식도 종료됨
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    // 서버 준비 대기
    std::this_thread::sleep_for(std::chrono::seconds(2));
}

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
        // === Mediapipe 서버 먼저 실행 ===
        start_server_background("mediapipe_server.exe");

        // === 설정 ===
        EyesDetector::Settings cfg;
        cfg.realtime_log = true;
        cfg.callback = [](const json& ev) {
            std::cout << "[CALLBACK] " << ev.dump() << std::endl;
        };

        EyesDetector det(cfg);
        det.start();

        cv::VideoCapture cap; // 처음엔 열지 않음(0~10s NO_CAMERA 만들기 위함)
        bool cap_opened = false;

        const auto t0 = Clock::now();
        cv::Mat frame;

        while (!g_stop.load(std::memory_order_relaxed)) {
            const auto now = Clock::now();
            const double elapsed_s = std::chrono::duration<double>(now - t0).count();

            const bool want_on = camera_should_be_on(elapsed_s);
            if (want_on && !cap_opened) {
                // 카메라 켜기
                cap.open(0);
                if (!cap.isOpened()) {
                    std::cerr << "[WARN] Failed to open camera (will retry)...\n";
                    // 잠깐 쉬고 다음 루프에서 재시도
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    continue;
                }
                cap_opened = true;
                std::cout << "[INFO] Camera ON at " << elapsed_s << "s\n";
            } else if (!want_on && cap_opened) {
                // 카메라 끄기
                cap.release();
                cap_opened = false;
                std::cout << "[INFO] Camera OFF at " << elapsed_s << "s\n";
            }

            if (cap_opened) {
                if (!cap.read(frame)) {
                    std::cerr << "[WARN] Camera read failed.\n";
                    // 읽기 실패 시 잠시 대기하고 재시도
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }
                det.onframe(frame); // 프레임 처리
            } else {
                // 카메라가 꺼진 동안에는 프레임을 보내지 않음 → NO_CAMERA 블록 생성 대상
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }

        json result = det.end();
        EyesDetector::print_result(result);

    } catch (const std::exception& e) {
        std::cerr << "[FATAL] " << e.what() << std::endl;
        return -1;
    }
    return 0;
}
