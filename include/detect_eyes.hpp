#pragma once
#include <string>
#include <vector>
#include <functional>
#include <json.hpp>
#include <opencv2/opencv.hpp>
#include <windows.h>
using json = nlohmann::json;

// ===== 설정 =====
struct Settings {
    double block_seconds = 2.0;
    double block_open_threshold = 0.80;
    double alert_after_drowsy_s = 3.0;
    double alert_after_noface_s = 3.0;
    double recover_after_drowsy_s = 2.0;
    double recover_after_noface_s = 1.0;
    bool realtime_log = false;
    std::string pipe_name = R"(\\.\pipe\blinkpipe)";
    std::function<void(const json&)> callback = nullptr;
};

// ===== EyesDetector 클래스 =====
class EyesDetector {
public:
    explicit EyesDetector(const Settings& cfg);
    ~EyesDetector();

    // 실행
    json run();

private:
    struct BlockAgg {
        uint64_t start_ms = 0;
        uint64_t end_ms   = 0;
        int total_frames  = 0;
        int open_frames   = 0;
        int closed_frames = 0;
        int noface_frames = 0;
        std::string label;
    };

    void handle_frame(const cv::Mat& frame, uint64_t ts_ms, uint64_t seq);
    void flush_block();
    void print_eye_status(const json& j) const;
    json make_result() const;

private:
    Settings cfg_;
    HANDLE hPipe_;
    cv::VideoCapture cap_;

    std::vector<BlockAgg> blocks_;
    BlockAgg cur_;
    int current_block_idx_ = -1;

    bool in_alert_drowsy_ = false;
    bool in_alert_noface_ = false;

    uint64_t drowsy_streak_start_ms_ = 0;
    uint64_t noface_streak_start_ms_ = 0;
    uint64_t open_streak_start_ms_   = 0;
    uint64_t face_streak_start_ms_   = 0;

    std::chrono::steady_clock::time_point t0_;
    uint64_t seq_ = 0;
};

// ===== 결과 출력 =====
void print_result(const json& result);
