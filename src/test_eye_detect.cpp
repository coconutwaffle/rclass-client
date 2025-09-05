#include "detect_eyes.hpp"
#include <opencv2/opencv.hpp>
#include <iostream>
#include <string>
#include <csignal>
#include <atomic>
#include <thread>
#include <chrono>
#include <windows.h>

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
