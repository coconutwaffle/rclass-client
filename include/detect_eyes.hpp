#pragma once
#include <string>
#include <vector>
#include <functional>
#include <json.hpp>
#include <opencv2/opencv.hpp>
#include <windows.h>
#include <chrono>

using json = nlohmann::json;


// ===== EyesDetector 클래스 =====
class EyesDetector {
public:
    // ===== 설정 =====
    struct Settings {
        double block_seconds = 2.0;
        double block_open_threshold = 0.80;
        double noface_ratio_threshold = 0.80; // (15) NOFACE 판정 임계치(프레임 비율)

        double alert_after_drowsy_s = 3.0;
        double alert_after_noface_s = 3.0;
        double recover_after_drowsy_s = 2.0;
        double recover_after_noface_s = 1.0;

        bool realtime_log = false;
        std::string pipe_base = R"(\\.\pipe\eye)";
        std::string pipe_tx_suffix = "_tx"; // C++ -> Python (frames)
        std::string pipe_rx_suffix = "_rx"; // Python -> C++ (results)
        int max_recv_fail = 10;


        std::function<void(const json&)> callback = nullptr;
        bool use_camera = true;   // 내부 캡처 모드 여부
        int camera_index = 0;
    };
    explicit EyesDetector(const Settings& cfg);
    ~EyesDetector();

    // 실행
    json run();

    void start();
    void onframe(const cv::Mat& frame);
    json end();
    static void print_result(const json& result);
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

    // (14) 상태기계: drowsy / noface 전이 관리
    struct StateMachine {
        // 구성 파라미터
        double alert_after_drowsy_ms = 3000.0;
        double alert_after_noface_ms = 3000.0;
        double recover_after_drowsy_ms = 2000.0;
        double recover_after_noface_ms = 1000.0;

        // 내부 상태
        bool in_alert_drowsy = false;
        bool in_alert_noface = false;

        uint64_t drowsy_streak_start = 0;
        uint64_t noface_streak_start = 0;
        uint64_t open_streak_start   = 0;
        uint64_t face_streak_start   = 0;

        // 입력을 한 프레임씩 처리하고, 발생 이벤트들을 리턴
        std::vector<json> update(bool face_present, bool eyes_open, bool drowsy_now, uint64_t ts_ms);
    };

    void send_frame(cv::Mat frame, uint64_t ts_ms, uint64_t seq);
    json recv_result();
    void recv_loop();
    void process_result(const json& j, uint64_t ts_ms);
    
    void flush_block();
    void add_gap_blocks(int new_block_idx, uint64_t block_len_ms);
    void print_eye_status(const json& j) const;
    json make_result() const;

    // ANSI 색상 활성화 (Windows VT)
    void enable_vt_color() const;

private:
    Settings cfg_;
    HANDLE hPipeTx_ = INVALID_HANDLE_VALUE; // write-only (frames)
    HANDLE hPipeRx_ = INVALID_HANDLE_VALUE; // read-only (results)
    cv::VideoCapture cap_;

    std::vector<BlockAgg> blocks_;
    BlockAgg cur_;
    int current_block_idx_ = -1;

    // 수신 스레드
    std::thread recv_thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> recv_failed_{false};

    // 상태/집계 보호
    mutable std::mutex state_mu_;

    StateMachine sm_; // (14) 상태기계 사용

    std::chrono::steady_clock::time_point t0_;
    uint64_t seq_ = 0;
};
