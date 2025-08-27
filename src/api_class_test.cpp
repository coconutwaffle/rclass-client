// test.cpp
#include <iostream>
#include <chrono>
#include <thread>
#include <string>
#include <iomanip>

#include "room_client.hpp"
#include <json.hpp>
#include "log.hpp"
#include "LocalTrackManager.hpp"

// WebRTC includes for PeerConnectionFactory
#include "api/create_peerconnection_factory.h"
#include "api/audio_codecs/builtin_audio_decoder_factory.h"
#include "api/audio_codecs/builtin_audio_encoder_factory.h"
#include "api/video_codecs/builtin_video_decoder_factory.h"
#include "api/video_codecs/builtin_video_encoder_factory.h"
#include "rtc_base/thread.h"

using json = nlohmann::json;
#include <iostream>
#include <string>
#include <sstream>
#include <limits>

inline void wait(const std::string &message = "Press Enter to continue...")
{
    std::cout << message;
    std::cout.flush();

    // 입력 버퍼 비우고 Enter 입력 기다림
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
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

rtc::scoped_refptr<webrtc::MediaStreamTrackInterface>
RunLocalTrackManagerInteractive(LocalTrackManager &tm,
                                LocalTrackManager::TrackType type)
{
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> selected_track = nullptr;

    auto devices = tm.ListDevices(type);
    if (devices.empty())
    {
        std::cout << "[Error] No devices available for this type.\n";
        return nullptr;
    }

    std::cout << "\n=============================\n";
    if (type == LocalTrackManager::TrackType::Audio)
        std::cout << " Audio Device List\n";
    else
        std::cout << " Video Device List\n";
    std::cout << "-----------------------------\n";

    for (size_t i = 0; i < devices.size(); ++i)
    {
        std::cout << "[" << i << "] " << devices[i] << "\n";
    }

    std::cout << "\nEnter index (empty = cancel): ";
    int index = ReadIndex(">>> index = ", 0, static_cast<int>(devices.size()) - 1, true);
    if (index < 0)
    {
        std::cout << "Canceled.\n";
        return nullptr;
    }

    selected_track = tm.GetTrack(type, index);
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

int main(int argc, char **argv)
{
    LocalTrackManager tm{};
    // tm.test_cv();
    // tm.test_cv_camera();
    auto onClose = [](sio::client::close_reason reason)
    {
        std::cout << "[INFO] socket closed. reason = " << reason << std::endl;
        // reason 값은 enum, 예: close_reason_normal, close_reason_drop 등
    };

    // 인자: <serverUrl> <roomId> <userId>
    std::string serverUrl = (argc > 1) ? argv[1] : "https://test.coconutwaffle.org:7000";
    std::string roomId = (argc > 2) ? argv[2] : "default-room";
    std::string userId = (argc > 3) ? argv[3] : "user-computer";

    LOGI("APP", "Starting client");
    LOGI("APP", "  serverUrl = " + serverUrl);
    LOGI("APP", "  roomId    = " + roomId);
    LOGI("APP", "  userId    = " + userId);

    try
    {

        // --- 콜백 등록 ---
        auto onDisconnect = [](const std::string &reason)
        {
            LOGI("EVENT", "Disconnected: " + reason);
        };
        auto onGroupsUpdated = [](const json &groups)
        {
            PRINT_JSON("Groups updated", groups);
        };
        auto onTransportState = [](const std::string &kind, const std::string &state)
        {
            LOGI("TRANSPORT", kind + " -> " + state);
        };
        auto onChatRecv = [](const json &msg)
        {
            PRINT_JSON("Chat message received", msg);
        };
        RoomClient client(serverUrl, 5000, onClose, onGroupsUpdated, onChatRecv, onTransportState);
        // --- 룸 조인 ---
        LOGI("JOIN", "Joining room...");
        client.join(roomId, userId);
        LOGI("JOIN", "Joined.");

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

        auto audio_track = RunLocalTrackManagerInteractive(tm, LocalTrackManager::TrackType::Audio);

        char answer;
        std::cout << "cv video (y/n): ";
        std::cin >> answer;
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        auto video_track = (answer == 'y' || answer == 'Y')
                               ? RunLocalTrackManagerInteractive(tm, LocalTrackManager::TrackType::VideoOpenCV)
                               : RunLocalTrackManagerInteractive(tm, LocalTrackManager::TrackType::Video);
        if (video_track && audio_track)
        {
            LOGI("MAIN", (std::string("Got track: kind=") + video_track->kind() + ", id=" + video_track->id()).c_str());
            LOGI("MAIN", (std::string("Got track: kind=") + audio_track->kind() + ", id=" + audio_track->id()).c_str());
            auto apid = client.startProducing(audio_track.get(), 300);
            auto vpid = client.startProducing(video_track.get(), 300);
            int gid = client.setGroup(0, vpid, apid, 300);
            LOGI("set_group", "gruop: " << gid << "  vpid = " << vpid << " apid: " << apid);
        }
        else
        {
            LOGI("MAIN", "No track selected.");
        }

        // --- 종료 ---
        wait();
        LOGI("APP", "Leaving room...");
        client.leave();
        LOGI("APP", "Bye.");
    }
    catch (const std::exception &e)
    {
        LOGE("APP", e.what());
        return 1;
    }
    return 0;
}
