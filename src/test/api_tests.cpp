#include "test/api_tests.hpp"
#include <iostream>
#include <chrono>
#include <thread>
#include <string>
#include <iomanip>
#include <vector>
#include <sstream>
#include <limits>

#include "room/room_client.hpp"
#include <json.hpp>
#include "log.hpp"
#include "track_manager/LocalTrackManager.hpp"
#include "track_manager/audio_playout_sink.hpp"

#include "api/video/i420_buffer.h"
#include "qt/raw_frame.hpp"
#include <api/media_stream_interface.h>
#include <cmath>

using json = nlohmann::json;
using namespace rclass;

class AudioDataObserver : public webrtc::AudioTrackSinkInterface {
public:
    ~AudioDataObserver() override = default;

    void OnData(const void* audio_data,
                int bits_per_sample,
                int sample_rate,
                size_t number_of_channels,
                size_t number_of_frames) override {
        
        const int16_t* samples = static_cast<const int16_t*>(audio_data);
        size_t sample_count = number_of_channels * number_of_frames;
        if (sample_count == 0) return;

        if (!has_printed_samples_ && sample_count > 10) {
            std::cout << "\n--- First 10 audio samples: ";
            for (int i = 0; i < 10; ++i) {
                std::cout << samples[i] << " ";
            }
            std::cout << "---\n";
            has_printed_samples_ = true;
        }

        double sum_sq = 0.0;
        for (size_t i = 0; i < sample_count; ++i) {
            double sample = samples[i] / 32768.0;
            sum_sq += sample * sample;
        }
        double rms = std::sqrt(sum_sq / sample_count);

        double dbfs = -120.0;
        if (rms > 0.0) {
            dbfs = 20 * std::log10(rms);
        }

        auto now = std::chrono::steady_clock::now();
        if (now - last_print_time_ > std::chrono::milliseconds(200)) {
            last_print_time_ = now;
            
            std::cout << "\rAudio Level: " << std::fixed << std::setprecision(2) << dbfs << " dBFS   ";
            std::cout.flush();
        }
    }
private:
    std::chrono::steady_clock::time_point last_print_time_ = std::chrono::steady_clock::now();
    bool has_printed_samples_ = false;
};

// Helper functions from api_class_test.cpp

// 픽셀 검사 도우미 (ARGB 메모리 순서: [B,G,R,A])
static void expect_rgb(const uint8_t *argb, int stride, int x, int y,
                       int exp_r, int exp_g, int exp_b, int tol = 1)
{
    const uint8_t *p = argb + y * stride + x * 4;
    const int r = p[2], g = p[1], b = p[0];
    auto is_near = [tol](int a, int b)
    { return std::abs(a - b) <= tol; };
    if (!(is_near(r, exp_r) && is_near(g, exp_g) && is_near(b, exp_b)))
    {
        std::cerr << "RGB mismatch at (" << x << "," << y << ") "
                  << "got=(" << r << "," << g << "," << b << "), "
                  << "exp=(" << exp_r << "," << exp_g << "," << exp_b << "), "
                  << "tol=" << tol << "\n";
        std::abort();
    }
}

// Y(0..255) → gray(Limited601) 기대값
// BT.601, Limited Range: C = Y - 16, gray ≈ round(1.164 * C)
static int y_to_gray_limited601(int y)
{
    int c = std::max(0, y - 16);
    int g = static_cast<int>(std::lround(1.164 * c)); // 255/219≈1.164
    if (g < 0)
        g = 0;
    else if (g > 255)
        g = 255;
    return g;
}

// 회색(Y=val, U=128, V=128) 프레임 생성
static webrtc::VideoFrame MakeGrayI420(int w, int h, uint8_t Yval)
{
    rtc::scoped_refptr<webrtc::I420Buffer> buf = webrtc::I420Buffer::Create(w, h);
    // Y
    for (int y = 0; y < h; ++y)
        std::memset(buf->MutableDataY() + y * buf->StrideY(), Yval, w);
    // U,V (1/2 크기)
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;
    for (int y = 0; y < ch; ++y)
    {
        std::memset(buf->MutableDataU() + y * buf->StrideU(), 128, cw);
        std::memset(buf->MutableDataV() + y * buf->StrideV(), 128, cw);
    }
    return webrtc::VideoFrame::Builder()
        .set_video_frame_buffer(buf)
        .set_timestamp_us(1234567)
        .build();
}

int ReadIndex(const std::string &prompt, int min, int max, bool allow_cancel = true)
{
    for (;;)
    {
        std::cout << prompt;
        std::string line;
        if (!std::getline(std::cin, line))
            return -1;
        if (line.empty() && allow_cancel)
            return -1;
        try
        {
            int val = std::stoi(line);
            if (val >= min && val <= max)
                return val;
        }
        catch (...)
        {
            // 다시 반복
        }
        std::cout << "Invalid input. Try again.\n";
    }
}

rtc::scoped_refptr<webrtc::AudioTrackInterface>
SelectAndCreateAudioTrack(LocalTrackManager &tm)
{
    auto devices = tm.getAudioDevices();
    if (devices.empty())
    {
        std::cout << "[Error] No audio devices available.\n";
        return nullptr;
    }

    std::cout << "\n=============================\n";
    std::cout << " Audio Device List\n";
    std::cout << "-----------------------------\n";

    for (size_t i = 0; i < devices.size(); ++i)
    {
        std::cout << "[" << i << "] " << devices[i].name << "\n";
    }

    std::cout << "\nEnter index (empty = cancel): ";
    int index = ReadIndex(">>> index = ", 0, static_cast<int>(devices.size()) - 1, true);
    if (index < 0)
    {
        std::cout << "Canceled.\n";
        return nullptr;
    }

    auto selected_track = tm.GetAudioTrack(&devices[index].id);
    
    if (!selected_track)
    {
        std::cout << "[Error] Failed to create audio track.\n";
        return nullptr;
    }

    std::ostringstream oss;
    oss << "SUCCESS: Track created. kind=" << selected_track->kind()
        << ", id=" << selected_track->id();
    std::cout << oss.str() << "\n";

    return selected_track;
}

rtc::scoped_refptr<webrtc::VideoTrackInterface>
SelectAndCreateVideoTrack(LocalTrackManager &tm, LocalTrackManager::VideoTrackType type)
{
    std::vector<DeviceInfo> devices;
    std::string device_type_name;

    switch(type) {
        case LocalTrackManager::VideoTrackType::kWebRTC:
            devices = tm.ListWebRtcVideoDevices();
            device_type_name = "WebRTC Video Device";
            break;
        case LocalTrackManager::VideoTrackType::kOpenCV:
            devices = tm.ListOpenCvVideoDevices();
            device_type_name = "OpenCV Video Device";
            break;
        case LocalTrackManager::VideoTrackType::kMonitor:
            devices = tm.getMonitors();
            device_type_name = "Monitor";
            break;
        case LocalTrackManager::VideoTrackType::kWindow:
            devices = tm.getWindows();
            device_type_name = "Window";
            break;
    }

    if (devices.empty())
    {
        std::cout << "[Error] No devices available for " << device_type_name << ".\n";
        return nullptr;
    }

    std::cout << "\n=============================\n";
    std::cout << " " << device_type_name << " List\n";
    std::cout << "-----------------------------\
";

    for (size_t i = 0; i < devices.size(); ++i)
    {
        std::cout << "[" << i << "] " << devices[i].name << "\n";
    }

    std::cout << "\nEnter index (empty = cancel): ";
    int index = ReadIndex(">>> index = ", 0, static_cast<int>(devices.size()) - 1, true);
    if (index < 0)
    {
        std::cout << "Canceled.\n";
        return nullptr;
    }

    auto selected_track = tm.GetVideoTrack(type, index);
    
    if (!selected_track)
    {
        std::cout << "[Error] Failed to create track.\n";
        return nullptr;
    }

    std::ostringstream oss;
    oss << "SUCCESS: Track created. kind=" << selected_track->kind()
        << ", id=" << selected_track->id();
    std::cout << oss.str() << "\n";

    return selected_track;
}


// Test function implementations

int test_raw_frame()
{
    const int W = 8, H = 6;

    auto run_one = [&](Range range, int y1, int y2) -> bool
    {
        // 1) 목적지 버퍼 제공
        std::vector<uint8_t> argb_buf;
        int argb_stride = 0;

        RequestARGBBuffer req = [&](int w, int h, int64_t ts_us) -> ARGBView
        {
            (void)ts_us;
            argb_stride = w * 4;
            argb_buf.resize(argb_stride * h);
            return ARGBView{argb_buf.data(), argb_stride, w, h, ts_us};
        };

        bool ready_called = false;
        int ready_w = 0, ready_h = 0;
        int64_t ready_ts = 0;

        ARGBReadyCallback on_ready = [&](const ARGBView &v)
        {
            ready_called = true;
            ready_w = v.w;
            ready_h = v.h;
            ready_ts = v.ts_us;
        };

        RawVideoSink sink(std::move(req), std::move(on_ready), range);

        // 2) 첫 프레임 (Y=y1)
        auto f1 = MakeGrayI420(W, H, static_cast<uint8_t>(y1));
        sink.OnFrame(f1);
        if (!ready_called)
        {
            std::cerr << "on_ready not called\n";
            return false;
        }
        if (ready_w != W || ready_h != H)
        {
            std::cerr << "Unexpected size: " << ready_w << "x" << ready_h
                      << " expected " << W << "x" << H << "\n";
            return false;
        }

        // 3) 기대값 계산 & 검증
        int g1 = (range == Range::FullJPEG) ? y1 : y_to_gray_limited601(y1);
        expect_rgb(argb_buf.data(), argb_stride, 0, 0, g1, g1, g1);
        expect_rgb(argb_buf.data(), argb_stride, W - 1, H - 1, g1, g1, g1);

        // 4) 두 번째 프레임 (Y=y2)
        ready_called = false;
        auto f2 = MakeGrayI420(W, H, static_cast<uint8_t>(y2));
        sink.OnFrame(f2);
        if (!ready_called)
        {
            std::cerr << "on_ready not called (2)\n";
            return false;
        }

        int g2 = (range == Range::FullJPEG) ? y2 : y_to_gray_limited601(y2);
        expect_rgb(argb_buf.data(), argb_stride, 3, 2, g2, g2, g2);

        return true;
    };

    // ✅ Limited601 모드 검증 (예: Y=80→74 부근, Y=200→213 부근)
    if (!run_one(Range::Limited601, 80, 200))
        return 1;

    // ✅ FullJPEG 모드 검증 (Y 그대로 기대)
    if (!run_one(Range::FullJPEG, 80, 200))
        return 1;

    std::cout << "RawVideoSink tests passed for both Limited601 and FullJPEG.\n";
    return 0;
}

void RunClassRoomAttendanceTest(RoomClient& client)
{
    try {
        LOGI("TEST", "Starting interactive class-room-attendance test...");

        // 1️⃣ 클래스 목록 조회
        std::vector<rclass::ClassData> classes;
        try {
            classes = client.listClasses(false);
            LOGI("CLASS", "Found " + std::to_string(classes.size()) + " classes");

            for (size_t i = 0; i < classes.size(); ++i) {
                const auto& c = classes[i];
                std::string line =
                    "[" + std::to_string(i) + "] " +
                    c.class_name +
                    " (id=" + c.classId +
                    ", alive=" + (c.alive ? "true" : "false") + ")";
                LOGI("CLASS", line);
            }
        } catch (const std::exception& e) {
            LOGE("CLASS LIST", e.what());
            return;
        }

        if (classes.empty()) {
            LOGI("TEST", "No classes found.");
            return;
        }

        // 🔸 사용자에게 클래스 선택 요청
        int classIndex = ReadIndex("\nSelect class index (-1 to cancel): ", -1, static_cast<int>(classes.size()) - 1);
        if (classIndex < 0 || classIndex >= (int)classes.size()) {
            LOGI("TEST", "Canceled.");
            return;
        }

        const auto& selectedClass = classes[classIndex];
        LOGI("TEST", "Selected class: " + selectedClass.class_name);

        // 2️⃣ 세션 목록 조회
        rclass::RoomListResponse roomList;
        try {
            roomList = client.listRoomsByClass(selectedClass.classId, 10, 0);
            LOGI("ROOM", "Found " + std::to_string(roomList.data.size()) +
                          " rooms (page " + std::to_string(roomList.offset / roomList.limit + 1) + ")");

            for (size_t i = 0; i < roomList.data.size(); ++i) {
                const auto& r = roomList.data[i];
                std::string line =
                    "[" + std::to_string(i) + "] " +
                    "room_id=" + r.room_id +
                    ", status=" + r.status +
                    ", lesson_start=" + std::to_string(r.lesson_start) +
                    ", lesson_end=" + std::to_string(r.lesson_end);
                LOGI("ROOM", line);
            }

            std::cout << "Cursor: offset=" << roomList.offset
                      << ", total=" << roomList.total << std::endl;

        } catch (const std::exception& e) {
            LOGE("ROOM LIST", e.what());
            return;
        }

        if (roomList.data.empty()) {
            LOGI("TEST", "No rooms found for class.");
            return;
        }

        // 🔸 사용자에게 세션 선택 요청
        int roomIndex = ReadIndex("\nSelect room index (-1 to cancel): ", -1, static_cast<int>(roomList.data.size()) - 1);
        if (roomIndex < 0 || roomIndex >= (int)roomList.data.size()) {
            LOGI("TEST", "Canceled.");
            return;
        }

        const auto& selectedRoom = roomList.data[roomIndex];
        LOGI("TEST", "Selected room_id: " + selectedRoom.room_id);

        // 3️⃣ 출결 결과 조회
        try {
            rclass::LessonAttendance attendance = client.getAttendanceResults(selectedRoom.room_id);
            const auto& results = attendance.results;

            LOGI("ATTENDANCE", "Found " + std::to_string(results.size()) + " student records");

            if (results.empty()) {
                std::cout << "No attendance records.\n";
                return;
            }

            std::cout << "\n=== Attendance Results ===\n";
            std::cout << "Lesson start: " << attendance.lesson_start
                    << ", end: " << attendance.lesson_end << "\n";

            for (const auto& [name, record] : results) {
                std::cout << "------------------------------------\n";
                std::cout << "Student: " << name << "\n";
                std::cout << "Status : " << record.status << "\n";
                std::cout << "Reason : " << record.reason << "\n";
                std::cout << "Guest  : " << (record.guest ? "Yes" : "No") << "\n";
                std::cout << "Detail : " << nlohmann::json(record.detail).dump(2) << "\n";

                // per_block 내용도 보고 싶으면
                std::cout << "Per-block summary: " << record.per_block.size() << " blocks\n";
                for (size_t i = 0; i < record.per_block.size(); ++i) {
                    const auto& b = record.per_block[i];
                    std::cout << "  [" << i << "] "
                            << b.start_ms << "–" << b.end_ms
                            << " | " << b.label
                            << " | open_ratio=" << b.open_ratio() << "\n";
                }
            }

        } catch (const std::exception& e) {
            LOGE("ATTENDANCE", std::string("Error: ") + e.what());
            return;
        }


        LOGI("TEST", "✅ Interactive attendance test completed.");

    } catch (const std::exception& e) {
        LOGE("TEST", e.what());
    }
}

void TestChat(RoomClient& client, const std::string& roomId)
{
    // --- 채팅 보내기 (broadcast) ---
    {
        std::string text = "Hello from C++ client";
        json send_to = nullptr; // broadcast라면 null
        LOGI("CHAT", "Sending message (broadcast): " + text);
        json sendRes = client.chatSend(text, "broadcast", send_to);
        PRINT_JSON("chatSend result", sendRes);
    }

    // --- 채팅 히스토리 조회 ---
    {
        json params = {
            {"room_id", roomId},
            {"limit", 20}
            // {"cursor", ...} 필요시 사용
        };
        LOGI("CHAT", "Fetching chat history...");
        json history = client.chatHistory(0, 100);
        PRINT_JSON("chatHistory", history);
    }
}

void TestGroups(RoomClient& client)
{
    // --- 그룹 간단 테스트 (옵션) ---
    {
        LOGI("GROUP", "Creating group...");
        int newId = client.setGroup(/*groupId*/ 0, std::string("NULL"), std::string("NULL"));
        LOGI("GROUP", "Created group id = " + std::to_string(newId));

        // 잠깐 대기 후 삭제
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        LOGI("GROUP", "Deleting group id = " + std::to_string(newId));
        int deleted = client.delGroup(newId);
        LOGI("GROUP", "Deleted group id = " + std::to_string(deleted));
    }
}

void TestMediaProduction(RoomClient& client, LocalTrackManager& tm)
{
    rtc::scoped_refptr<webrtc::AudioTrackInterface> audio_track = nullptr;
    std::cout << "\n--- Select Audio Source ---\n";
    std::cout << "1. Select Audio Device\n";
    std::cout << "0. Skip Audio\n";
    int audio_choice = ReadIndex(">>> choice = ", 0, 1, false);

    if (audio_choice == 1) {
        audio_track = SelectAndCreateAudioTrack(tm);
    } else {
        std::cout << "Skipping audio track creation.\n";
    }

    std::unique_ptr<rclass::AudioPlayoutSink> playout_sink;
    if (audio_track) {
        auto devices = rclass::AudioPlayoutSink::ListDevices();
        if (!devices.empty()) {
            std::cout << "\n--- Select Audio Playout Device (Speaker) ---\n";
            for (size_t i = 0; i < devices.size(); ++i) {
                std::cout << "[" << i << "] " << devices[i].name << "\n";
            }
            std::cout << "Enter index to loopback audio (empty = skip): ";
            int playout_index = ReadIndex(">>> index = ", 0, static_cast<int>(devices.size()) - 1, true);

            if (playout_index >= 0) {
                try {
                    playout_sink = std::make_unique<rclass::AudioPlayoutSink>(&devices[playout_index].id);
                    audio_track->AddSink(playout_sink.get());
                    LOGI("MAIN", "Added playout sink to audio track. Loopback is active.");
                } catch (const std::exception& e) {
                    LOGE("MAIN", "Failed to create playout sink: " << e.what());
                }
            }
        }
    }

    std::cout << "\n--- Select Video Source ---\n";
    std::cout << "1. WebRTC Camera\n";
    std::cout << "2. OpenCV Camera\n";
    std::cout << "3. Monitor Capture\n";
    std::cout << "4. Window Capture\n";
    std::cout << "0. Skip Video\n";
    
    int video_choice = ReadIndex(">>> choice = ", 0, 4, false);

    rtc::scoped_refptr<webrtc::VideoTrackInterface> video_track = nullptr;

    switch(video_choice) {
        case 1:
            video_track = SelectAndCreateVideoTrack(tm, LocalTrackManager::VideoTrackType::kWebRTC);
            break;
        case 2:
            video_track = SelectAndCreateVideoTrack(tm, LocalTrackManager::VideoTrackType::kOpenCV);
            break;
        case 3:
            video_track = SelectAndCreateVideoTrack(tm, LocalTrackManager::VideoTrackType::kMonitor);
            break;
        case 4:
            video_track = SelectAndCreateVideoTrack(tm, LocalTrackManager::VideoTrackType::kWindow);
            break;
        case 0:
        default:
            std::cout << "Skipping video track creation.\n";
            break;
    }

    std::unique_ptr<AudioDataObserver> audio_observer;
    if (audio_track) {
        audio_observer = std::make_unique<AudioDataObserver>();
        audio_track->AddSink(audio_observer.get());
        LOGI("MAIN", "Added audio observer to track.");
    }

    if (video_track && audio_track)
    {
        LOGI("MAIN", (std::string("Got track: kind=") + video_track->kind() + ", id=" + video_track->id()).c_str());
        LOGI("MAIN", (std::string("Got track: kind=") + audio_track->kind() + ", id=" + audio_track->id()).c_str());
        auto apid = client.startProducing(audio_track, 300);
        auto vpid = client.startProducing(video_track, 300);
        int gid = client.setGroup(0, vpid, apid, 300);
        LOGI("set_group", "gruop: " << gid << "  vpid = " << vpid << " apid: " << apid);
    }
    else if (audio_track)
    {
        LOGI("MAIN", "Producing audio only.");
        LOGI("MAIN", (std::string("Got track: kind=") + audio_track->kind() + ", id=" + audio_track->id()).c_str());
        auto apid = client.startProducing(audio_track, 300);
        int gid = client.setGroup(0, "", apid, 300);
        LOGI("set_group", "gruop: " << gid << " apid: " << apid);
    }
    else if (video_track)
    {
        LOGI("MAIN", "Producing video only.");
        LOGI("MAIN", (std::string("Got track: kind=") + video_track->kind() + ", id=" + video_track->id()).c_str());
        auto vpid = client.startProducing(video_track, 300);
        int gid = client.setGroup(0, vpid, "", 300);
        LOGI("set_group", "gruop: " << gid << " vpid: " << vpid);
    }
    else
    {
        LOGI("MAIN", "No tracks to produce.");
    }

    if (audio_track || video_track) {
        std::cout << "\n\nProducing media. Press Enter to stop and exit...\n";
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        std::cin.get();
    }

    if (audio_track && audio_observer) {
        audio_track->RemoveSink(audio_observer.get());
        LOGI("MAIN", "Removed audio observer from track.");
    }
    if (audio_track && playout_sink) {
        audio_track->RemoveSink(playout_sink.get());
        LOGI("MAIN", "Removed playout sink from track.");
    }
}

void TestLogging(RoomClient& client)
{
    json j = {
        {"log", {{"per_block", {{{"closed_frames", 0}, {"end_ms", 2000}, {"label", "NO_CAMERA"}, {"noface_frames", 0}, {"open_frames", 0}, {"open_ratio", 0.0}, {"start_ms", 0}, {"total_frames", 0}}}}, {"summary", {{"blocks", 1}, {"frame_open_ratio", 0.0}, {"no_camera_blocks", 1}, {"noface_blocks", 0}, {"notopen_blocks", 0}, {"open_blocks", 0}, {"total_closed", 0}, {"total_frames", 0}, {"total_noface", 0}, {"total_open", 0}}}}}};
    try {
        client.logComplete(j);
    } catch(const std::exception& e)
    {
        LOGE("logcomp test", e.what());
    }
}
