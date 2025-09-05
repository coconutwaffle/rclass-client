#include "detect_eyes.hpp"
#include <opencv2/opencv.hpp>
#include <windows.h>
#include <iomanip>
#include <sstream>
#include <iostream>
#include <chrono>
#include <csignal>
#include <stdexcept>

using Clock = std::chrono::steady_clock;

// ANSI 색상
#define RESET   "\033[0m"
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"

// ===== IO 유틸 (3) 정확 바이트 전송/수신 =====
static bool write_all(HANDLE h, const void* buf, DWORD len) {
    const uint8_t* p = static_cast<const uint8_t*>(buf);
    DWORD done = 0;
    while (done < len) {
        DWORD w = 0;
        if (!WriteFile(h, p + done, len - done, &w, NULL)) return false;
        if (w == 0) return false;
        done += w;
    }
    return true;
}
static bool read_all(HANDLE h, void* buf, DWORD len) {
    uint8_t* p = static_cast<uint8_t*>(buf);
    DWORD done = 0;
    while (done < len) {
        DWORD r = 0;
        if (!ReadFile(h, p + done, len - done, &r, NULL)) return false;
        if (r == 0) return false;
        done += r;
    }
    return true;
}
static std::string quote_arg(const std::string& s) {
    if (s.find(' ') == std::string::npos) return s;
    std::ostringstream oss; oss << '"' << s << '"'; return oss.str();
}

void EyesDetector::launch_server_() {
    // 커맨드라인 구성: mediapipe_server.exe --pipe-base ... --tx-suffix ... --rx-suffix ...
    std::ostringstream cmd;
    cmd << quote_arg(cfg_.server_exe_path)
        << " --pipe-base " << quote_arg(cfg_.pipe_base)
        << " --tx-suffix " << quote_arg(cfg_.pipe_tx_suffix)
        << " --rx-suffix " << quote_arg(cfg_.pipe_rx_suffix);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::string cmdline = cmd.str();

    BOOL ok = CreateProcessA(
        nullptr,                        // lpApplicationName
        cmdline.data(),                 // lpCommandLine (가변 버퍼)
        nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW,               // 콘솔 숨김
        nullptr, nullptr,
        &si, &pi
    );
    if (!ok) {
        DWORD e = GetLastError();
        throw std::runtime_error("Failed to start mediapipe_server.exe, winerr=" + std::to_string(e) +
                                 " cmd=" + cmdline);
    }

    // Job Object: 부모 종료 시 자식도 종료
    hJob_ = CreateJobObject(nullptr, nullptr);
    if (hJob_) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(hJob_, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
        AssignProcessToJobObject(hJob_, pi.hProcess);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    // 서버 부팅 대기 (파이프 생성까지 잠깐)
    Sleep(cfg_.server_boot_wait_ms);
}

// ===== StateMachine 구현 (14) =====
std::vector<json> EyesDetector::StateMachine::update(bool face_present, bool eyes_open, bool drowsy_now, uint64_t ts_ms) {
    std::vector<json> events;

    // --- NOFACE 처리 ---
    if (!face_present) {
        if (noface_streak_start == 0) noface_streak_start = ts_ms;
        face_streak_start = 0;

        // 얼굴 사라지면 drowsy 해제
        drowsy_streak_start = 0;
        open_streak_start   = 0;
        if (in_alert_drowsy) {
            in_alert_drowsy = false; // 해제 이벤트는 별도로 요구되지 않아 미발행
        }

        if (!in_alert_noface && ts_ms - noface_streak_start >= (uint64_t)alert_after_noface_ms) {
            in_alert_noface = true;
            events.push_back(json{
                {"event","noface_start"},
                {"since_ms", noface_streak_start},
                {"until_ms", ts_ms},
                {"duration_ms", ts_ms - noface_streak_start}
            });
        }
    } else {
        noface_streak_start = 0;

        if (in_alert_noface) {
            if (face_streak_start == 0) face_streak_start = ts_ms;
            if (ts_ms - face_streak_start >= (uint64_t)recover_after_noface_ms) {
                events.push_back(json{
                    {"event","recovered"},
                    {"from","noface"},
                    {"since_ms", face_streak_start},
                    {"until_ms", ts_ms},
                    {"duration_ms", ts_ms - face_streak_start}
                });
                in_alert_noface = false;
                face_streak_start = 0;
            }
        }
    }

    // --- DROWSY(양눈 감김) 처리 ---
    if (face_present && drowsy_now) {
        if (drowsy_streak_start == 0) drowsy_streak_start = ts_ms;
        open_streak_start = 0;

        if (!in_alert_drowsy && ts_ms - drowsy_streak_start >= (uint64_t)alert_after_drowsy_ms) {
            in_alert_drowsy = true;
            events.push_back(json{
                {"event","drowsy_start"},
                {"since_ms", drowsy_streak_start},
                {"until_ms", ts_ms},
                {"duration_ms", ts_ms - drowsy_streak_start}
            });
        }
    } else {
        drowsy_streak_start = 0;

        if (in_alert_drowsy) {
            if (eyes_open) {
                if (open_streak_start == 0) open_streak_start = ts_ms;
                if (ts_ms - open_streak_start >= (uint64_t)recover_after_drowsy_ms) {
                    events.push_back(json{
                        {"event","recovered"},
                        {"from","drowsy"},
                        {"since_ms", open_streak_start},
                        {"until_ms", ts_ms},
                        {"duration_ms", ts_ms - open_streak_start}
                    });
                    in_alert_drowsy = false;
                    open_streak_start = 0;
                }
            } else {
                open_streak_start = 0;
            }
        }
    }

    return events;
}

// ===== VT 컬러 활성화 =====
void EyesDetector::enable_vt_color() const {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE) return;
    DWORD mode = 0;
    if (!GetConsoleMode(hOut, &mode)) return;
    SetConsoleMode(hOut, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */);
}

// ===== ctor/dtor =====
EyesDetector::EyesDetector(const Settings& cfg) : cfg_(cfg) {
    enable_vt_color();

    sm_.alert_after_drowsy_ms   = cfg_.alert_after_drowsy_s   * 1000.0;
    sm_.alert_after_noface_ms   = cfg_.alert_after_noface_s   * 1000.0;
    sm_.recover_after_drowsy_ms = cfg_.recover_after_drowsy_s * 1000.0;
    sm_.recover_after_noface_ms = cfg_.recover_after_noface_s * 1000.0;
    launch_server_();
}

EyesDetector::~EyesDetector() {
    try { end(); } catch (...) {}  // 이미 종료 상태여도 예외 없이 안전하게
    if (hJob_) {
        CloseHandle(hJob_);
        hJob_ = nullptr;
    }
}

// ===== start =====
void EyesDetector::start() {
    if (running_) return; // 이미 시작됨

    // --- 파이프 이름 구성 ---
    const std::string pipe_tx = cfg_.pipe_base + cfg_.pipe_tx_suffix; // write
    const std::string pipe_rx = cfg_.pipe_base + cfg_.pipe_rx_suffix; // read

    // --- 파이프 연결 재시도 ---
    auto connect_pipe = [](const std::string& name, DWORD access)->HANDLE{
        HANDLE h = INVALID_HANDLE_VALUE;
        DWORD lastErr = 0;
        for (int i = 0; i < 50; ++i) { // ~5s
            h = CreateFileA(name.c_str(), access, 0, NULL, OPEN_EXISTING, 0, NULL);
            if (h != INVALID_HANDLE_VALUE) break;
            lastErr = GetLastError();
            Sleep(100);
        }
        if (h == INVALID_HANDLE_VALUE) {
            throw std::runtime_error("Failed to connect to pipe: " + name +
                                     " err=" + std::to_string(lastErr));
        }
        return h;
    };

    hPipeTx_ = connect_pipe(pipe_tx, GENERIC_WRITE); // C++ -> Python
    hPipeRx_ = connect_pipe(pipe_rx, GENERIC_READ);  // Python -> C++

    // --- 세션 초기화 ---
    {
        std::lock_guard<std::mutex> lk(state_mu_);
        blocks_.clear(); cur_ = BlockAgg{};
        current_block_idx_ = 0;
        cur_.start_ms = 0;
        seq_ = 0;
    }
    t0_ = std::chrono::steady_clock::now();
    last_frame_ts_ms_.store(0, std::memory_order_relaxed); // 아직 프레임 없음

    recv_failed_ = false;
    running_ = true;
    recv_thread_ = std::thread(&EyesDetector::recv_loop, this);
    nocam_thread_ = std::thread(&EyesDetector::nocamera_loop, this);

    std::cout << "Connected to Python server (TX=" << pipe_tx << ", RX=" << pipe_rx << ").\n";
}
// ===== onframe =====
void EyesDetector::onframe(const cv::Mat& frame_in) {
    if (!running_) return;

    // ts 생성 (세션 기준 상대 ms)
    const auto now = std::chrono::steady_clock::now();
    const uint64_t ts_ms = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(now - t0_).count();

    last_frame_ts_ms_.store(ts_ms, std::memory_order_relaxed);
    // 프레임 전송 (send_frame이 내부에서 변환/복사 수행)
    cv::Mat frame = frame_in; // send_frame는 값 복사 인자라 안전
    uint64_t seq = 0;
    {
        std::lock_guard<std::mutex> lk(state_mu_);
        seq = seq_++;
    }
    send_frame(frame, ts_ms, seq);
}

// ===== end =====
json EyesDetector::end() {
    if (!running_) {
        // 이미 종료되었으면 마지막 결과만 구성해서 리턴
        return make_result();
    }

    running_ = false;

    if (recv_thread_.joinable())
        recv_thread_.join();
    if (nocam_thread_.joinable()) 
        nocam_thread_.join();
    if (cap_.isOpened())
        cap_.release();

    if (hPipeTx_ != INVALID_HANDLE_VALUE) {
        CloseHandle(hPipeTx_);
        hPipeTx_ = INVALID_HANDLE_VALUE;
    }
    if (hPipeRx_ != INVALID_HANDLE_VALUE) {
        CloseHandle(hPipeRx_);
        hPipeRx_ = INVALID_HANDLE_VALUE;
    }

    flush_block();
    return make_result();
}


void EyesDetector::recv_loop() {
    int recv_fail = 0;

    while (running_) {
        try {
            json j = recv_result();               // 파이프에서 결과 1건
            recv_fail = 0;                        // 성공 시 실패 카운트 리셋

            // ts: 서버가 echo한 client_ts 사용 (없으면 0)
            uint64_t ts_ms = j.value("client_ts", 0ULL);
            process_result(j, ts_ms);
        }
        catch (const std::exception& e) {
            if (!running_) break;                 // 정상 종료 중
            if (++recv_fail >= cfg_.max_recv_fail) {
                recv_failed_ = true;
                break;
            }
            Sleep(10);                            // 잠깐 쉬고 재시도
        }
    }
}

void EyesDetector::process_result(const json& j, uint64_t ts_ms) {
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
        flush_block();
        if (current_block_idx_ != -1 && block_idx > current_block_idx_ + 1) {
            add_gap_blocks(block_idx, block_len_ms);
        }
        cur_ = BlockAgg{};
        cur_.start_ms = (uint64_t)block_idx * block_len_ms;
        current_block_idx_ = block_idx;
    }

    cur_.total_frames++;
    if (eyes_open) cur_.open_frames++;
    else if (no_face) cur_.noface_frames++;
    else cur_.closed_frames++;

    // ---- 상태기계 이벤트 ----
    auto events = sm_.update(face_present, eyes_open, drowsy_now, ts_ms);
    if (cfg_.callback) {
        for (auto& ev : events) cfg_.callback(ev);
    }
}


// ===== gap 블록 채우기 (5) =====
void EyesDetector::add_gap_blocks(int new_block_idx, uint64_t block_len_ms) {
    // current_block_idx_는 이미 flush 되었다고 가정
    int next_idx = current_block_idx_ + 1;
    for (int i = next_idx; i < new_block_idx; ++i) {
        BlockAgg gap{};
        gap.start_ms     = (uint64_t)i * block_len_ms;
        gap.end_ms       = (uint64_t)(i + 1) * block_len_ms;
        gap.total_frames = 0;
        gap.open_frames  = 0;
        gap.closed_frames= 0;
        gap.noface_frames= 0;
        gap.label        = "NO_CAMERA";  // ← 기존 "GAP"을 NO_CAMERA로 통일
        blocks_.push_back(gap);
    }
}

// ===== send_frame =====
void EyesDetector::send_frame(cv::Mat frame, uint64_t ts_ms, uint64_t seq) {
    // Mat 연속성/채널 보장
    if (!frame.isContinuous()) frame = frame.clone();
    if (frame.type() != CV_8UC3) {
        if (frame.channels() == 4) cv::cvtColor(frame, frame, cv::COLOR_BGRA2BGR);
        else if (frame.channels() == 1) cv::cvtColor(frame, frame, cv::COLOR_GRAY2BGR);
        else frame = cv::Mat(frame.rows, frame.cols, CV_8UC3);
    }

    // 헤더 생성
    json header;
    header["w"]   = frame.cols;
    header["h"]   = frame.rows;
    header["ts"]  = ts_ms;
    header["seq"] = seq;

    const std::string header_str = header.dump();
    const std::vector<uint8_t> header_bytes(header_str.begin(), header_str.end());
    const uint32_t header_len = static_cast<uint32_t>(header_bytes.size());

    const size_t img_bytes = frame.total() * frame.elemSize();
    std::vector<uint8_t> payload(4 + header_len + img_bytes);
    memcpy(payload.data(), &header_len, 4);
    memcpy(payload.data() + 4, header_bytes.data(), header_len);
    memcpy(payload.data() + 4 + header_len, frame.data, img_bytes);

    const uint32_t msg_len = static_cast<uint32_t>(payload.size());
    if (!write_all(hPipeTx_, &msg_len, 4)) throw std::runtime_error("Pipe write failed (len)");
    if (!write_all(hPipeTx_, payload.data(), msg_len)) throw std::runtime_error("Pipe write failed (payload)");
}

// ===== recv_result =====
json EyesDetector::recv_result() {
    uint32_t res_len = 0;
    if (!read_all(hPipeRx_, &res_len, 4)) throw std::runtime_error("Pipe read failed (len)");
    std::vector<uint8_t> res_buf(res_len);
    if (!read_all(hPipeRx_, res_buf.data(), res_len)) throw std::runtime_error("Pipe read failed (payload)");

    try {
        return json::parse(res_buf.begin(), res_buf.end());
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("JSON parse error: ") + e.what());
    }
}

// ===== flush_block =====
void EyesDetector::flush_block() {
    if (current_block_idx_ == -1) return;

    const uint64_t block_len_ms = (uint64_t)(cfg_.block_seconds * 1000.0);

    // 이 블록의 시간 경계 보정
    if (cur_.start_ms == 0) {
        cur_.start_ms = (uint64_t)current_block_idx_ * block_len_ms;
    }
    cur_.end_ms = (uint64_t)(current_block_idx_ + 1) * block_len_ms;

    // 프레임이 전혀 없으면 NO_CAMERA로 라벨링하여 push
    if (cur_.total_frames == 0) {
        cur_.label = "NO_CAMERA";
        // 명확성을 위해 카운터 0 유지
        cur_.open_frames = 0;
        cur_.closed_frames = 0;
        cur_.noface_frames = 0;

        blocks_.push_back(cur_);
        cur_ = BlockAgg{};
        return;
    }

    // 프레임이 있는 블록의 라벨 결정
    if (cur_.noface_frames >= (int)std::ceil(cur_.total_frames * cfg_.noface_ratio_threshold)) {
        cur_.label = "NOFACE";
    } else {
        double open_ratio = (double)cur_.open_frames / (double)cur_.total_frames;
        cur_.label = (open_ratio >= cfg_.block_open_threshold) ? "OPEN" : "NOT_OPEN";
    }

    blocks_.push_back(cur_);
    cur_ = BlockAgg{};
}


// ===== make_result =====
json EyesDetector::make_result() const {
    long long total_frames = 0, total_open = 0, total_closed = 0, total_noface = 0;
    int open_blocks = 0, notopen_blocks = 0, noface_blocks = 0, nocam_blocks = 0;

    for (auto& b : blocks_) {
        total_frames += b.total_frames;
        total_open   += b.open_frames;
        total_closed += b.closed_frames;
        total_noface += b.noface_frames;

        if (b.label == "OPEN") {
            open_blocks++;
        } else if (b.label == "NOFACE") {
            noface_blocks++;
        } else if (b.label == "NO_CAMERA") {
            nocam_blocks++;
        } else {
            // NOT_OPEN
            notopen_blocks++;
        }
    }

    const double frame_open_ratio = (total_frames > 0)
        ? (double)total_open / (double)total_frames : 0.0;

    json result;
    result["summary"] = {
        {"blocks", (int)blocks_.size()},
        {"open_blocks", open_blocks},
        {"notopen_blocks", notopen_blocks},
        {"noface_blocks", noface_blocks},
        {"no_camera_blocks", nocam_blocks},   // 추가됨
        {"total_frames", total_frames},
        {"total_open", total_open},
        {"total_closed", total_closed},
        {"total_noface", total_noface},
        {"frame_open_ratio", frame_open_ratio}
    };

    json arr = json::array();
    for (auto& b : blocks_) {
        double r = (b.total_frames > 0)
            ? (double)b.open_frames / (double)b.total_frames : 0.0;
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
        std::cout << "ts(ms)\tseq\tLeft\t\tRight\t\tproc(ms)\n";
        header_printed = true;
    }

    uint64_t ts   = j.value("client_ts", 0ULL);
    uint64_t seq  = j.value("seq", 0ULL);
    int proc_ms   = j.value("proc_ms", 0);

    if (j.value("no_face", false)) {
        std::cout << ts << "\t"
                  << seq << "\t"
                  << YELLOW "NOFACE" RESET << "\t"
                  << YELLOW "NOFACE" RESET << "\t"
                  << proc_ms
                  << std::endl;
        return;
    }

    float left  = j.value("left", 0.0f);
    float right = j.value("right", 0.0f);
    bool left_closed  = j.value("left_closed", false);
    bool right_closed = j.value("right_closed", false);

    std::string left_txt  = left_closed  ? (RED "close" RESET) : (GREEN "open " RESET);
    std::string right_txt = right_closed ? (RED "close" RESET) : (GREEN "open " RESET);

    std::ostringstream l, r;
    l << left_txt  << "(" << std::fixed << std::setprecision(3) << left  << ")";
    r << right_txt << "(" << std::fixed << std::setprecision(3) << right << ")";

    std::cout << ts << "\t"
              << seq << "\t"
              << l.str() << "\t"
              << r.str() << "\t"
              << proc_ms
              << std::endl;
}

// ===== print_result (글로벌 함수) =====
void EyesDetector::print_result(const json& result) {
    auto s = result["summary"];
    std::cout << "\n========== SUMMARY ==========\n";
    std::cout << "Blocks: " << (int)s["blocks"]
              << " (OPEN=" << (int)s["open_blocks"]
              << ", NOT_OPEN=" << (int)s["notopen_blocks"]
              << ", NOFACE=" << (int)s["noface_blocks"]
              << ", NO_CAMERA=" << (int)s["no_camera_blocks"] << ")\n"; // 추가

    std::cout << "Frames: total=" << (long long)s["total_frames"]
              << ", open=" << (long long)s["total_open"]
              << ", closed=" << (long long)s["total_closed"]
              << ", no_face=" << (long long)s["total_noface"] << "\n";
    std::cout << "Overall OPEN ratio (frame-based): "
              << std::fixed << std::setprecision(3)
              << (double)s["frame_open_ratio"] << "\n";

    std::cout << "\n[Per-block]\n";
    std::cout << " start_ms ~ end_ms | label      | frames(open/closed/noface) | open_ratio\n";

    for (auto& b : result["per_block"]) {
        std::cout << " " << std::setw(7) << (uint64_t)b["start_ms"]
                  << " ~ " << std::setw(7) << (uint64_t)b["end_ms"]
                  << " | " << std::setw(10) << (std::string)b["label"]   // 칸폭 살짝 넓힘
                  << " | " << (int)b["total_frames"]
                  << " (" << (int)b["open_frames"]
                  << "/" << (int)b["closed_frames"]
                  << "/" << (int)b["noface_frames"] << ")"
                  << " | " << std::fixed << std::setprecision(3)
                  << (double)b["open_ratio"] << "\n";
    }
    std::cout << "=============================\n";
}

void EyesDetector::nocamera_loop() {
    const uint64_t alert_after_ms   = (uint64_t)(cfg_.alert_after_nocamera_s   * 1000.0);
    const uint64_t recover_after_ms = (uint64_t)(cfg_.recover_after_nocamera_s * 1000.0);
    const uint64_t frame_timeout_ms = (uint64_t)cfg_.nocamera_frame_timeout_ms; // ★ 설정 사용

    while (running_) {
        const auto now = std::chrono::steady_clock::now();
        const uint64_t ts_ms = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(now - t0_).count();

        const uint64_t last = last_frame_ts_ms_.load(std::memory_order_relaxed);
        const bool has_any_frame = (last > 0);
        const uint64_t since_last = has_any_frame ? (ts_ms - last) : ts_ms;

        if (!in_alert_nocamera_.load(std::memory_order_relaxed)) {
            // 아직 경보 아님 → 미수신 지속 시 경보
            if (since_last >= alert_after_ms) {
                if (nocam_streak_start_ == 0) nocam_streak_start_ = ts_ms - since_last;
                in_alert_nocamera_.store(true, std::memory_order_relaxed);
                recam_streak_start_ = 0;

                if (cfg_.callback) {
                    cfg_.callback(json{
                        {"event","nocamera_start"},
                        {"since_ms", nocam_streak_start_},
                        {"until_ms", ts_ms},
                        {"duration_ms", ts_ms - nocam_streak_start_}
                    });
                }
            }
        } else {
            // 경보 중 → 일정 시간 정상 수신이면 회복
            const bool receiving_ok = has_any_frame && (ts_ms - last) <= frame_timeout_ms;

            if (receiving_ok) {
                if (recam_streak_start_ == 0) recam_streak_start_ = ts_ms;
                if (ts_ms - recam_streak_start_ >= recover_after_ms) {
                    in_alert_nocamera_.store(false, std::memory_order_relaxed);
                    nocam_streak_start_ = 0;

                    if (cfg_.callback) {
                        cfg_.callback(json{
                            {"event","recovered"},
                            {"from","nocamera"},
                            {"since_ms", recam_streak_start_},
                            {"until_ms", ts_ms},
                            {"duration_ms", ts_ms - recam_streak_start_}
                        });
                    }
                    recam_streak_start_ = 0;
                }
            } else {
                recam_streak_start_ = 0;
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(cfg_.nocamera_poll_ms));
    }
}

// 진행 중 블록/완료 블록 라벨 결정 공통 유틸
std::string EyesDetector::classify_block_label_(const BlockAgg& b) const {
    if (b.total_frames == 0) return "NO_CAMERA";

    if (b.noface_frames >= (int)std::ceil(b.total_frames * cfg_.noface_ratio_threshold)) {
        return "NOFACE";
    }
    const double open_ratio = (double)b.open_frames / (double)b.total_frames;
    return (open_ratio >= cfg_.block_open_threshold) ? "OPEN" : "NOT_OPEN";
}

// 락을 잡은 상태에서 스냅샷 결과 생성 (상태 불변)
json EyesDetector::make_result_nolock(bool include_current_block) const {
    // 1) 임시 블록 배열 구성
    std::vector<BlockAgg> tmp = blocks_;

    if (include_current_block && current_block_idx_ != -1) {
        BlockAgg cur = cur_; // 복사
        const uint64_t block_len_ms = (uint64_t)(cfg_.block_seconds * 1000.0);

        // 진행 중 블록의 시간 경계 임시 세팅
        if (cur.start_ms == 0) cur.start_ms = (uint64_t)current_block_idx_ * block_len_ms;
        // 스냅샷에서는 블록 끝을 "정규 블록 경계"로 맞춰 보여줌
        cur.end_ms = (uint64_t)(current_block_idx_ + 1) * block_len_ms;

        cur.label = classify_block_label_(cur);
        tmp.push_back(cur);
    }

    // 2) 요약 집계
    long long total_frames = 0, total_open = 0, total_closed = 0, total_noface = 0;
    int open_blocks = 0, notopen_blocks = 0, noface_blocks = 0, nocam_blocks = 0;

    for (const auto& b : tmp) {
        total_frames += b.total_frames;
        total_open   += b.open_frames;
        total_closed += b.closed_frames;
        total_noface += b.noface_frames;

        if (b.label == "OPEN") open_blocks++;
        else if (b.label == "NOFACE") noface_blocks++;
        else if (b.label == "NO_CAMERA") nocam_blocks++;
        else notopen_blocks++;
    }

    const double frame_open_ratio = (total_frames > 0)
        ? (double)total_open / (double)total_frames : 0.0;

    // 3) JSON 구성
    json result;
    result["summary"] = {
        {"blocks", (int)tmp.size()},
        {"open_blocks", open_blocks},
        {"notopen_blocks", notopen_blocks},
        {"noface_blocks", noface_blocks},
        {"no_camera_blocks", nocam_blocks},
        {"total_frames", total_frames},
        {"total_open", total_open},
        {"total_closed", total_closed},
        {"total_noface", total_noface},
        {"frame_open_ratio", frame_open_ratio}
    };

    json arr = json::array();
    for (const auto& b : tmp) {
        double r = (b.total_frames > 0)
            ? (double)b.open_frames / (double)b.total_frames : 0.0;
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

// 외부 공개 스냅샷 API (락 획득 → 내부 헬퍼 호출)
json EyesDetector::snapshot(bool include_current_block) {
    std::lock_guard<std::mutex> lk(state_mu_);
    return make_result_nolock(include_current_block);
}
