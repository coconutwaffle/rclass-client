#pragma once
#include <string>
#include <vector>
#include <functional>
#include <json.hpp>
#include <opencv2/opencv.hpp>
#include <windows.h>
#include <chrono>
#include  <export_api.hpp>
using json = nlohmann::json;


// ===== EyesDetector 클래스 =====
class EXPORT_API EyesDetector {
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

        double alert_after_nocamera_s   = 1.0;  // 프레임 미수신 지속 시 경보 발생 지연(초)
        double recover_after_nocamera_s = 0.5;  // 프레임 재개 후 회복 확정 지연(초)
        int    nocamera_poll_ms         = 20;   // 워치독 폴링 주기(ms)
        int    nocamera_frame_timeout_ms = 200;
    
        bool realtime_log = false;
        std::string pipe_base = R"(\\.\pipe\eye)";
        std::string pipe_tx_suffix = "_tx"; // C++ -> Python (frames)
        std::string pipe_rx_suffix = "_rx"; // Python -> C++ (results)
        std::string server_exe_path = "mediapipe_server.exe";
        int server_boot_wait_ms = 1500;
        int max_recv_fail = 10;


        std::function<void(const json&)> callback = nullptr;
    };
    struct BlockAgg {
        uint64_t start_ms = 0;
        uint64_t end_ms   = 0;
        int total_frames  = 0;
        int open_frames   = 0;
        int closed_frames = 0;
        int noface_frames = 0;
        std::string label = "NO_CAMERA";
        std::uint64_t duration_ms() const {
            return (end_ms >= start_ms) ? (end_ms - start_ms) : 0ULL;
        }
        double open_ratio() const {
            return (total_frames > 0)
                ? static_cast<double>(open_frames) / static_cast<double>(total_frames)
                : 0.0;
        }
    };
    struct Summary {
        int blocks = 0;
        double frame_open_ratio = 0.0;
        int no_camera_blocks = 0;
        int noface_blocks = 0;
        int notopen_blocks = 0;
        int open_blocks = 0;
        int total_closed = 0;
        int total_frames = 0;
        int total_noface = 0;
        int total_open = 0;
    };
    explicit EyesDetector(const Settings& cfg);
    ~EyesDetector();

    // 실행
    void start();
    void onframe(const cv::Mat& frame);
    json end();
    json snapshot(bool include_current_block = true);
    static void print_result(const json& result);
private:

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
    void launch_server_();

    void flush_block();
    void add_gap_blocks(int new_block_idx, uint64_t block_len_ms);
    void print_eye_status(const json& j) const;
    json make_result() const;

    // ANSI 색상 활성화 (Windows VT)
    void enable_vt_color() const;
    void nocamera_loop();
    
    // 락을 잡은 상태에서 결과를 만드는 내부 헬퍼 (상태 변경 없음)
    json make_result_nolock(bool include_current_block) const;
    // 한 블록 라벨 계산 유틸(현재 블록에도 재사용)
    std::string classify_block_label_(const BlockAgg& b) const;
private:
    Settings cfg_;
    HANDLE hPipeTx_ = INVALID_HANDLE_VALUE; // write-only (frames)
    HANDLE hPipeRx_ = INVALID_HANDLE_VALUE; // read-only (results)
    HANDLE hJob_ = nullptr;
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
    
    std::thread nocam_thread_;
    std::atomic<uint64_t> last_frame_ts_ms_{0}; // 마지막 onframe 시각(ms)
    std::atomic<bool> in_alert_nocamera_{false};
    uint64_t nocam_streak_start_{0};
    uint64_t recam_streak_start_{0}; // 프레임 재개 안정화 타이머

    std::chrono::steady_clock::time_point t0_;
    uint64_t seq_ = 0;
};

inline void to_json(json& j, const EyesDetector::BlockAgg& b) {
    j = json{
        {"start_ms",      b.start_ms},
        {"end_ms",        b.end_ms},
        {"label",         b.label},
        {"total_frames",  b.total_frames},
        {"open_frames",   b.open_frames},
        {"closed_frames", b.closed_frames},
        {"noface_frames", b.noface_frames},
        {"open_ratio",    b.open_ratio()} // 계산 필드지만 조회 편의상 함께 내보냄
    };
}

inline void from_json(const json& j, EyesDetector::BlockAgg& b) {
    b.start_ms      = j.value("start_ms",      0ULL);
    b.end_ms        = j.value("end_ms",        0ULL);
    b.label         = j.value("label",         std::string{"NO_CAMERA"});
    b.total_frames  = j.value("total_frames",  0);
    b.open_frames   = j.value("open_frames",   0);
    b.closed_frames = j.value("closed_frames", 0);
    b.noface_frames = j.value("noface_frames", 0);
}

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(EyesDetector::Summary,
    blocks, frame_open_ratio,
    no_camera_blocks, noface_blocks,
    notopen_blocks, open_blocks,
    total_closed, total_frames,
    total_noface, total_open
)