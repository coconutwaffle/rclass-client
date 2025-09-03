// EyesDetect.cpp
#include <detect_eyes.hpp>
#include <windows.h>
#include <opencv2/opencv.hpp>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstdint>

using Clock = std::chrono::steady_clock;

// ANSI 색상
#define RESET   "\033[0m"
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"

// ===== SIGINT 처리 =====
static volatile std::sig_atomic_t g_stop = 0;
static void on_sigint(int) { g_stop = 1; }

// ===== 블록 집계 =====
struct BlockAgg {
    uint64_t start_ms = 0;
    uint64_t end_ms   = 0;
    int total_frames  = 0;
    int open_frames   = 0;
    int closed_frames = 0;
    int noface_frames = 0;
    std::string label; // "OPEN" / "NOT_OPEN"
};

static void print_eye_status(const json& j) {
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

    const float left  = j.value("left", 0.0f);
    const float right = j.value("right", 0.0f);
    const bool left_closed  = j.value("left_closed", false);
    const bool right_closed = j.value("right_closed", false);

    const std::string left_state  = left_closed  ? (RED "close" RESET) : (GREEN "open " RESET);
    const std::string right_state = right_closed ? (RED "close" RESET) : (GREEN "open " RESET);

    std::ostringstream l, r;
    l << left_state  << "(" << std::fixed << std::setprecision(3) << left  << ")";
    r << right_state << "(" << std::fixed << std::setprecision(3) << right << ")";

    std::cout << std::setw(12) << j.value("client_ts", 0ULL)
              << std::setw(10) << j.value("seq", 0ULL)
              << std::setw(15) << l.str()
              << std::setw(20) << r.str()
              << std::endl;
}

json detect_eyes(const Settings& cfg) {
    // SIGINT
    std::signal(SIGINT, on_sigint);

    // 파이프 연결
    HANDLE hPipe = CreateFileA(
        cfg.pipe_name.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        0, NULL, OPEN_EXISTING, 0, NULL
    );
    if (hPipe == INVALID_HANDLE_VALUE) {
        std::cerr << "Failed to connect to pipe: " << cfg.pipe_name << "\n";
        return 1;
    }
    std::cout << "Connected to Python server.\n";

    // 카메라
    cv::VideoCapture cap(0);
    if(!cap.isOpened()){
        std::cerr << "Failed to open camera.\n";
        CloseHandle(hPipe);
        return 1;
    }

    const auto t0 = Clock::now();
    auto ms_from_start = [&](const Clock::time_point& t){
        return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(t - t0).count();
    };

    const uint64_t block_len_ms       = (uint64_t)(cfg.block_seconds * 1000.0);
    const uint64_t alert_drowsy_ms    = (uint64_t)(cfg.alert_after_drowsy_s * 1000.0);
    const uint64_t alert_noface_ms    = (uint64_t)(cfg.alert_after_noface_s * 1000.0);
    const uint64_t recover_drowsy_ms  = (uint64_t)(cfg.recover_after_drowsy_s * 1000.0);
    const uint64_t recover_noface_ms  = (uint64_t)(cfg.recover_after_noface_s * 1000.0);

    uint64_t seq = 0;

    // 블록 집계
    std::vector<BlockAgg> blocks;
    BlockAgg cur;
    int current_block_idx = -1;

    // 독립 경보 상태
    bool in_alert_drowsy = false;
    bool in_alert_noface = false;

    uint64_t drowsy_streak_start_ms = 0; // 얼굴 있고 양눈 감김
    uint64_t noface_streak_start_ms = 0; // 얼굴 없음

    uint64_t open_streak_start_ms   = 0; // (drowsy 복귀) 얼굴 있고 양눈 open
    uint64_t face_streak_start_ms   = 0; // (noface 복귀) 얼굴 감지

    cv::Mat frame;

    while (!g_stop && cap.read(frame)) {
        // ---- 타임스탬프/시퀀스 ----
        const auto now = Clock::now();
        const uint64_t ts_ms = ms_from_start(now);

        // ---- 헤더(클라이언트 → 서버) ----
        json header;
        header["w"]  = frame.cols;
        header["h"]  = frame.rows;
        header["ts"] = ts_ms;     // 세션 상대 ms
        header["seq"] = seq++;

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
        if(!WriteFile(hPipe, &msg_len, 4, &written, NULL)) break;
        if(!WriteFile(hPipe, payload.data(), msg_len, &written, NULL)) break;

        // ---- 응답 수신 ----
        uint32_t res_len = 0;
        if(!ReadFile(hPipe, &res_len, 4, &read, NULL)) break;
        std::vector<uint8_t> res_buf(res_len);
        if(!ReadFile(hPipe, res_buf.data(), res_len, &read, NULL)) break;

        json j = json::parse(res_buf.begin(), res_buf.end(), nullptr, false);
        if (j.is_discarded()) {
            std::cerr << "JSON parse error\n";
            continue;
        }

        print_eye_status(j);

        // ---- 상태 해석 ----
        const bool no_face = j.value("no_face", false);
        const bool left_closed  = j.value("left_closed", true);
        const bool right_closed = j.value("right_closed", true);

        const bool face_present = !no_face;
        const bool eyes_open  = face_present && (!left_closed) && (!right_closed);
        const bool drowsy_now = face_present && left_closed && right_closed; // 양눈 감김

        // ---- 블록 인덱스/집계 ----
        int block_idx = (int)(ts_ms / block_len_ms);
        if (block_idx != current_block_idx) {
            if (current_block_idx != -1 && cur.total_frames > 0) {
                cur.end_ms = (uint64_t)((uint64_t)(current_block_idx + 1) * block_len_ms);
                if (cur.noface_frames >= cur.total_frames * 0.8) {
                    cur.label = "NOFACE";
                } else{
                    const double open_ratio = (cur.total_frames > 0) ? (double)cur.open_frames / (double)cur.total_frames : 0.0;
                    cur.label = (open_ratio >= cfg.block_open_threshold) ? "OPEN" : "NOT_OPEN";
                }
                blocks.push_back(cur);
            }
            cur = BlockAgg{};
            cur.start_ms = (uint64_t)block_idx * block_len_ms;
            current_block_idx = block_idx;
        }

        cur.total_frames++;
        if (eyes_open) cur.open_frames++;
        else if (no_face) cur.noface_frames++;
        else cur.closed_frames++;

        // ===== drowsy(양눈 감김) 경보/복귀 =====
        if (drowsy_now) {
            if (drowsy_streak_start_ms == 0) drowsy_streak_start_ms = ts_ms;
            open_streak_start_ms = 0; // 복귀 카운트 리셋

            if (!in_alert_drowsy && ts_ms - drowsy_streak_start_ms >= alert_drowsy_ms) {
                in_alert_drowsy = true;
                if (cfg.callback) {
                    cfg.callback(json{
                        {"event","drowsy_start"},
                        {"since_ms", drowsy_streak_start_ms},
                        {"until_ms", ts_ms},
                        {"duration_ms", ts_ms - drowsy_streak_start_ms}
                    });
                }
            }
        } else {
            drowsy_streak_start_ms = 0;

            if (in_alert_drowsy) {
                if (eyes_open) {
                    if (open_streak_start_ms == 0) open_streak_start_ms = ts_ms;
                    if (ts_ms - open_streak_start_ms >= recover_drowsy_ms) {
                        if (cfg.callback) {
                            cfg.callback(json{
                                {"event","recovered"},
                                {"from","drowsy"},
                                {"since_ms", open_streak_start_ms},
                                {"until_ms", ts_ms},
                                {"duration_ms", ts_ms - open_streak_start_ms}
                            });
                        }
                        in_alert_drowsy = false;
                        open_streak_start_ms = 0;
                    }
                } else {
                    open_streak_start_ms = 0;
                }
            }
        }

        // ===== noface(얼굴 없음) 경보/복귀 =====
        if (!face_present) {
            if (noface_streak_start_ms == 0) noface_streak_start_ms = ts_ms;
            face_streak_start_ms = 0;

            drowsy_streak_start_ms = 0;
            open_streak_start_ms   = 0;
            if (in_alert_drowsy) {
                in_alert_drowsy = false; // drowsy 경보 강제 해제
                // 필요하다면 "종료 사유" 이벤트를 추가적으로 발행할 수도 있음
                // if (cfg.callback) cfg.callback({{"event","ended"}, {"which","drowsy"}, {"by","noface"}});
            }


            if (!in_alert_noface && ts_ms - noface_streak_start_ms >= alert_noface_ms) {
                in_alert_noface = true;
                if (cfg.callback) {
                    cfg.callback(json{
                        {"event","noface_start"},
                        {"since_ms", noface_streak_start_ms},
                        {"until_ms", ts_ms},
                        {"duration_ms", ts_ms - noface_streak_start_ms}
                    });
                }
            }
        } else {
            noface_streak_start_ms = 0;

            if (in_alert_noface) {
                // 얼굴이 보이기만 하면 복귀
                if (face_streak_start_ms == 0) face_streak_start_ms = ts_ms;
                if (ts_ms - face_streak_start_ms >= recover_noface_ms) {
                    if (cfg.callback) {
                        cfg.callback(json{
                            {"event","recovered"},
                            {"from","noface"},
                            {"since_ms", face_streak_start_ms},
                            {"until_ms", ts_ms},
                            {"duration_ms", ts_ms - face_streak_start_ms}
                        });
                    }
                    in_alert_noface = false;
                    face_streak_start_ms = 0;
                }
            }
        }
    }

    // 마지막 블록 마감
    if (current_block_idx != -1 && cur.total_frames > 0) {
        cur.end_ms = (uint64_t)((uint64_t)(current_block_idx + 1) * block_len_ms);
        if (cur.noface_frames >= cur.total_frames * 0.8) {
            cur.label = "NOFACE";
        } else{
            const double open_ratio = (cur.total_frames > 0) ? (double)cur.open_frames / (double)cur.total_frames : 0.0;
            cur.label = (open_ratio >= cfg.block_open_threshold) ? "OPEN" : "NOT_OPEN";
        }
        blocks.push_back(cur);
    }

    // 요약
    int total_frames = 0, total_open = 0, total_closed = 0, total_noface = 0;
    int open_blocks = 0, notopen_blocks = 0, noface_blocks = 0;

    for (auto& b : blocks) {
        total_frames += b.total_frames;
        total_open   += b.open_frames;
        total_closed += b.closed_frames;
        total_noface += b.noface_frames;
        if (b.label == "OPEN") open_blocks++;
        else if (b.label == "NOFACE") noface_blocks++;
        else notopen_blocks++;
    }

    const double frame_open_ratio =
        (total_frames > 0) ? (double)total_open / total_frames : 0.0;

    json result;
    result["summary"] = {
        {"blocks", (int)blocks.size()},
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
    for (auto& b : blocks) {
        const double r =
            (b.total_frames > 0) ? (double)b.open_frames / b.total_frames : 0.0;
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

    CloseHandle(hPipe);
    return result;
}

// ===== 유틸 =====
static bool parse_double(const char* s, double& out) {
    char* end=nullptr; out = std::strtod(s, &end); return (end && *end=='\0');
}

static bool parse_bool(const char* s, bool& out) {
    std::string v = s; for (auto& c : v) c = (char)tolower(c);
    if (v=="1" || v=="true" || v=="yes" || v=="on")  { out = true;  return true; }
    if (v=="0" || v=="false"|| v=="no"  || v=="off") { out = false; return true; }
    return false;
}

// ===== argv 진입점 =====
int run_test_from_argv(int argc, char** argv) {
    Settings cfg;

    for (int i=1; i<argc; ++i) {
        std::string a = argv[i];
        auto need_val = [&](int i){ return i+1<argc; };

        if (a=="--block-seconds"   && need_val(i)) { parse_double(argv[++i], cfg.block_seconds); }
        else if (a=="--open-thresh"   && need_val(i)) { parse_double(argv[++i], cfg.block_open_threshold); }
        else if (a=="--alert-drowsy"  && need_val(i)) { parse_double(argv[++i], cfg.alert_after_drowsy_s); }
        else if (a=="--alert-noface"  && need_val(i)) { parse_double(argv[++i], cfg.alert_after_noface_s); }
        else if (a=="--recover-drowsy"&& need_val(i)) { parse_double(argv[++i], cfg.recover_after_drowsy_s); }
        else if (a=="--recover-noface"&& need_val(i)) { parse_double(argv[++i], cfg.recover_after_noface_s); }

        // realtime_log: 플래그/값 둘 다 허용
        else if (a=="--realtime_log") {
            if (need_val(i) && argv[i+1][0] != '-') { // 값이 붙은 형태: true/false 등
                bool b; if (parse_bool(argv[++i], b)) cfg.realtime_log = b;
            } else {
                cfg.realtime_log = true; // 값 없이 주면 켠다
            }
        }

        else if (a=="--pipe" && need_val(i)) { cfg.pipe_name = argv[++i]; }

        else if (a=="-v" || a=="--verbose") { cfg.realtime_log = true; }
        else if (a=="-h" || a=="--help") {
            std::cout <<
              "Usage: app [options]\n"
              "  --block-seconds N         Block length in seconds (default 2.0)\n"
              "  --open-thresh R           Block OPEN threshold ratio (default 0.80)\n"
              "  --alert-drowsy M          Drowsy alert seconds (default 3.0)\n"
              "  --alert-noface M          No-face alert seconds (default 3.0)\n"
              "  --recover-drowsy K        Drowsy recover seconds (default 2.0)\n"
              "  --recover-noface K        No-face recover seconds (default 1.0)\n"
              "  --realtime_log [bool]     Print per-frame status (flag or true/false)\n"
              "  --pipe PATH               Named pipe (default \\\\.\\pipe\\blinkpipe)\n"
              "  -v, --verbose             Alias of --realtime_log\n";
            return 0;
        }
        else {
            std::cerr << "Unknown option: " << a << "\n";
        }
    }

    // 캡처 없는 람다는 함수 포인터로 자동 변환
    cfg.callback = [](const json& ev) {
        std::cout << "\033[33m[CALLBACK]\033[0m " << ev.dump() << std::endl;
    };
    auto res = detect_eyes(cfg);
    print_result(res);
    return 0;
}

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
