#include "detect_eyes.hpp"
#include <opencv2/opencv.hpp>
#include <windows.h>
#include <iomanip>
#include <sstream>
#include <iostream>
#include <chrono>
#include <csignal>

using Clock = std::chrono::steady_clock;

// ANSI 색상
#define RESET   "\033[0m"
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"

// ===== SIGINT 처리 =====
static volatile std::sig_atomic_t g_stop = 0;
static void on_sigint(int) { g_stop = 1; }

// ===== ctor/dtor =====
EyesDetector::EyesDetector(const Settings& cfg) : cfg_(cfg) {
    std::signal(SIGINT, on_sigint);

    hPipe_ = CreateFileA(
        cfg_.pipe_name.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        0, NULL, OPEN_EXISTING, 0, NULL
    );
    if (hPipe_ == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Failed to connect to pipe: " + cfg_.pipe_name);
    }

    cap_.open(0);
    if (!cap_.isOpened()) {
        CloseHandle(hPipe_);
        throw std::runtime_error("Failed to open camera");
    }

    t0_ = Clock::now();
    std::cout << "Connected to Python server.\n";
}

EyesDetector::~EyesDetector() {
    if (hPipe_ != INVALID_HANDLE_VALUE) {
        CloseHandle(hPipe_);
    }
}

// ===== run =====
json EyesDetector::run() {
    cv::Mat frame;
    while (!g_stop && cap_.read(frame)) {
        const auto now = Clock::now();
        const uint64_t ts_ms =
            (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(now - t0_).count();

        handle_frame(frame, ts_ms, seq_++);
    }

    flush_block();
    return make_result();
}

// ===== handle_frame =====
void EyesDetector::handle_frame(const cv::Mat& frame, uint64_t ts_ms, uint64_t seq) {
    // ---- 헤더(클라이언트 → 서버) ----
    json header;
    header["w"]   = frame.cols;
    header["h"]   = frame.rows;
    header["ts"]  = ts_ms;   // 세션 상대 ms
    header["seq"] = seq;

    const std::string header_str = header.dump();
    const std::vector<uint8_t> header_bytes(header_str.begin(), header_str.end());
    const uint32_t header_len = static_cast<uint32_t>(header_bytes.size());

    const size_t img_bytes = frame.total() * frame.elemSize();
    std::vector<uint8_t> payload(4 + header_len + img_bytes);
    memcpy(payload.data(), &header_len, 4);
    memcpy(payload.data() + 4, header_bytes.data(), header_len);
    memcpy(payload.data() + 4 + header_len, frame.data, img_bytes);

    // 전체 메시지 = 길이(4바이트) + payload
    const uint32_t msg_len = static_cast<uint32_t>(payload.size());
    DWORD written = 0, read = 0;
    if(!WriteFile(hPipe_, &msg_len, 4, &written, NULL)) return;
    if(!WriteFile(hPipe_, payload.data(), msg_len, &written, NULL)) return;

    // ---- 응답 수신 ----
    uint32_t res_len = 0;
    if(!ReadFile(hPipe_, &res_len, 4, &read, NULL)) return;
    std::vector<uint8_t> res_buf(res_len);
    if(!ReadFile(hPipe_, res_buf.data(), res_len, &read, NULL)) return;

    json j = json::parse(res_buf.begin(), res_buf.end(), nullptr, false);
    if (j.is_discarded()) {
        std::cerr << "JSON parse error\n";
        return;
    }

    if (cfg_.realtime_log) {
        print_eye_status(j);
    }

    // ---- 상태 해석 ----
    const bool no_face = j.value("no_face", false);
    const bool left_closed  = j.value("left_closed", true);
    const bool right_closed = j.value("right_closed", true);

    const bool face_present = !no_face;
    const bool eyes_open  = face_present && (!left_closed) && (!right_closed);
    const bool drowsy_now = face_present && left_closed && right_closed; // 양눈 감김

    // ---- 블록 인덱스/집계 ----
    const uint64_t block_len_ms = (uint64_t)(cfg_.block_seconds * 1000.0);
    int block_idx = (int)(ts_ms / block_len_ms);
    if (block_idx != current_block_idx_) {
        flush_block(); // 이전 블록 마감

        cur_ = BlockAgg{};
        cur_.start_ms = (uint64_t)block_idx * block_len_ms;
        current_block_idx_ = block_idx;
    }

    cur_.total_frames++;
    if (eyes_open) cur_.open_frames++;
    else if (no_face) cur_.noface_frames++;
    else cur_.closed_frames++;

    // ===== drowsy(양눈 감김) 경보/복귀 =====
    if (drowsy_now) {
        if (drowsy_streak_start_ms_ == 0) drowsy_streak_start_ms_ = ts_ms;
        open_streak_start_ms_ = 0; // 복귀 카운트 리셋

        if (!in_alert_drowsy_ && ts_ms - drowsy_streak_start_ms_ >= (uint64_t)(cfg_.alert_after_drowsy_s * 1000.0)) {
            in_alert_drowsy_ = true;
            if (cfg_.callback) {
                cfg_.callback(json{
                    {"event","drowsy_start"},
                    {"since_ms", drowsy_streak_start_ms_},
                    {"until_ms", ts_ms},
                    {"duration_ms", ts_ms - drowsy_streak_start_ms_}
                });
            }
        }
    } else {
        drowsy_streak_start_ms_ = 0;

        if (in_alert_drowsy_) {
            if (eyes_open) {
                if (open_streak_start_ms_ == 0) open_streak_start_ms_ = ts_ms;
                if (ts_ms - open_streak_start_ms_ >= (uint64_t)(cfg_.recover_after_drowsy_s * 1000.0)) {
                    if (cfg_.callback) {
                        cfg_.callback(json{
                            {"event","recovered"},
                            {"from","drowsy"},
                            {"since_ms", open_streak_start_ms_},
                            {"until_ms", ts_ms},
                            {"duration_ms", ts_ms - open_streak_start_ms_}
                        });
                    }
                    in_alert_drowsy_ = false;
                    open_streak_start_ms_ = 0;
                }
            } else {
                open_streak_start_ms_ = 0;
            }
        }
    }

    // ===== noface(얼굴 없음) 경보/복귀 =====
    if (!face_present) {
        if (noface_streak_start_ms_ == 0) noface_streak_start_ms_ = ts_ms;
        face_streak_start_ms_ = 0;

        // 얼굴이 사라지면 drowsy 경보 강제 해제
        drowsy_streak_start_ms_ = 0;
        open_streak_start_ms_   = 0;
        if (in_alert_drowsy_) {
            in_alert_drowsy_ = false;
        }

        if (!in_alert_noface_ && ts_ms - noface_streak_start_ms_ >= (uint64_t)(cfg_.alert_after_noface_s * 1000.0)) {
            in_alert_noface_ = true;
            if (cfg_.callback) {
                cfg_.callback(json{
                    {"event","noface_start"},
                    {"since_ms", noface_streak_start_ms_},
                    {"until_ms", ts_ms},
                    {"duration_ms", ts_ms - noface_streak_start_ms_}
                });
            }
        }
    } else {
        noface_streak_start_ms_ = 0;

        if (in_alert_noface_) {
            if (face_streak_start_ms_ == 0) face_streak_start_ms_ = ts_ms;
            if (ts_ms - face_streak_start_ms_ >= (uint64_t)(cfg_.recover_after_noface_s * 1000.0)) {
                if (cfg_.callback) {
                    cfg_.callback(json{
                        {"event","recovered"},
                        {"from","noface"},
                        {"since_ms", face_streak_start_ms_},
                        {"until_ms", ts_ms},
                        {"duration_ms", ts_ms - face_streak_start_ms_}
                    });
                }
                in_alert_noface_ = false;
                face_streak_start_ms_ = 0;
            }
        }
    }
}

// ===== flush_block =====
void EyesDetector::flush_block() {
    if (current_block_idx_ == -1 || cur_.total_frames == 0) return;

    const uint64_t block_len_ms = (uint64_t)(cfg_.block_seconds * 1000.0);
    cur_.end_ms = (uint64_t)(current_block_idx_ + 1) * block_len_ms;

    if (cur_.noface_frames >= cur_.total_frames * 0.8) {
        cur_.label = "NOFACE";
    } else {
        double open_ratio = (double)cur_.open_frames / cur_.total_frames;
        cur_.label = (open_ratio >= cfg_.block_open_threshold) ? "OPEN" : "NOT_OPEN";
    }

    blocks_.push_back(cur_);
}

// ===== make_result =====
json EyesDetector::make_result() const {
    int total_frames = 0, total_open = 0, total_closed = 0, total_noface = 0;
    int open_blocks = 0, notopen_blocks = 0, noface_blocks = 0;

    for (auto& b : blocks_) {
        total_frames += b.total_frames;
        total_open   += b.open_frames;
        total_closed += b.closed_frames;
        total_noface += b.noface_frames;
        if (b.label == "OPEN") open_blocks++;
        else if (b.label == "NOFACE") noface_blocks++;
        else notopen_blocks++;
    }

    const double frame_open_ratio = (total_frames > 0)
        ? (double)total_open / total_frames : 0.0;

    json result;
    result["summary"] = {
        {"blocks", (int)blocks_.size()},
        {"open_blocks", open_blocks},
        {"notopen_blocks", notopen_blocks},
        {"noface_blocks", noface_blocks},
        {"total_frames", total_frames},
        {"total_open", total_open},
        {"total_closed", total_closed},
        {"total_noface", total_noface},
        {"frame_open_ratio", frame_open_ratio}
    };

    json arr = json::array();
    for (auto& b : blocks_) {
        double r = (b.total_frames > 0)
            ? (double)b.open_frames / b.total_frames : 0.0;
        arr.push_back({
            {"start_ms", b.start_ms},
            {"end_ms", b.end_ms},
            {"label", b.label},
            {"total_frames", b.total_frames},
            {"open_frames", b.open_frames},
            {"closed_frames", b.closed_frames},
            {"noface_frames", b.noface_frames},
            {"open_ratio", r}
        });
    }
    result["per_block"] = arr;
    return result;
}

// ===== print_eye_status =====
void EyesDetector::print_eye_status(const json& j) const {
    static bool header_printed = false;
    if (!header_printed) {
        std::cout << std::fixed << std::setprecision(3);
        std::cout << std::setw(12) << "ts(ms)"
                  << std::setw(10) << "seq"
                  << std::setw(15) << "Left"
                  << std::setw(20) << "Right"
                  << std::endl;
        header_printed = true;
    }

    if (j.value("no_face", false)) {
        std::cout << std::setw(12) << j.value("client_ts", 0ULL)
                  << std::setw(10) << j.value("seq", 0ULL)
                  << std::setw(15) << (YELLOW "NOFACE" RESET)
                  << std::setw(20) << (YELLOW "NOFACE" RESET)
                  << std::endl;
        return;
    }

    float left  = j.value("left", 0.0f);
    float right = j.value("right", 0.0f);
    bool left_closed  = j.value("left_closed", false);
    bool right_closed = j.value("right_closed", false);

    std::string left_state  = left_closed  ? (RED "close" RESET) : (GREEN "open " RESET);
    std::string right_state = right_closed ? (RED "close" RESET) : (GREEN "open " RESET);

    std::ostringstream l, r;
    l << left_state << "(" << std::fixed << std::setprecision(3) << left << ")";
    r << right_state << "(" << std::fixed << std::setprecision(3) << right << ")";

    std::cout << std::setw(12) << j.value("client_ts", 0ULL)
              << std::setw(10) << j.value("seq", 0ULL)
              << std::setw(15) << l.str()
              << std::setw(20) << r.str()
              << std::endl;
}

// ===== print_result (글로벌 함수) =====
void print_result(const json& result) {
    auto s = result["summary"];
    std::cout << "\n========== SUMMARY ==========\n";
    std::cout << "Blocks: " << s["blocks"]
              << " (OPEN=" << s["open_blocks"]
              << ", NOT_OPEN=" << s["notopen_blocks"]
              << ", NOFACE=" << s["noface_blocks"] << ")\n";
    std::cout << "Frames: total=" << s["total_frames"]
              << ", open=" << s["total_open"]
              << ", closed=" << s["total_closed"]
              << ", no_face=" << s["total_noface"] << "\n";
    std::cout << "Overall OPEN ratio (frame-based): "
              << std::fixed << std::setprecision(3)
              << (double)s["frame_open_ratio"] << "\n";

    std::cout << "\n[Per-block]\n";
    std::cout << " start_ms ~ end_ms | label | frames(open/closed/noface) | open_ratio\n";

    for (auto& b : result["per_block"]) {
        std::cout << " " << std::setw(7) << (int)b["start_ms"]
                  << " ~ " << std::setw(7) << (int)b["end_ms"]
                  << " | " << std::setw(8) << (std::string)b["label"]
                  << " | " << (int)b["total_frames"]
                  << " (" << (int)b["open_frames"]
                  << "/" << (int)b["closed_frames"]
                  << "/" << (int)b["noface_frames"] << ")"
                  << " | " << std::fixed << std::setprecision(3)
                  << (double)b["open_ratio"] << "\n";
    }
    std::cout << "=============================\n";
}
