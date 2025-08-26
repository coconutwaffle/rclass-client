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

inline void wait(const std::string& message = "Press Enter to continue...")
{
    std::cout << message;
    std::cout.flush();

    // 입력 버퍼 비우고 Enter 입력 기다림
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
}

static int ReadInt(const std::string &prompt,
                   int min_value,
                   int max_value,
                   bool allow_cancel = true,
                   int cancel_value = -1)
{
    while (true)
    {
        std::cout << prompt;
        std::string line;
        if (!std::getline(std::cin, line))
        {
            // 입력 스트림이 닫혔으면 취소
            return cancel_value;
        }
        if (line.empty() && allow_cancel)
        {
            return cancel_value; // 엔터만 치면 취소로 간주
        }
        try
        {
            size_t pos = 0;
            int v = std::stoi(line, &pos, 10);
            if (pos != line.size())
                throw std::invalid_argument("junk");
            if (v < min_value || v > max_value)
            {
                std::cout << "out range. (" << min_value << " ~ " << max_value << ")\n";
                continue;
            }
            return v;
        }
        catch (...)
        {
            std::cout << "Please enter an integer.\n";
        }
    }
}

rtc::scoped_refptr<webrtc::MediaStreamTrackInterface>
RunLocalTrackManagerInteractive(LocalTrackManager &tm)
{
    LOGI("TEST", "--- Starting LocalTrackManager Interactive ---");

    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> selected_track = nullptr;

    for (;;)
    {
        std::cout << "\n=============================\n"
                     " LocalTrackManager Menu\n"
                     "-----------------------------\n"
                     " 1) Acquire Audio Track\n"
                     " 2) Acquire Video Track\n"
                     " q) Quit\n"
                     "=============================\n"
                     "Select: ";

        std::string choice;
        if (!std::getline(std::cin, choice))
            break;
        if (choice == "q" || choice == "Q")
            break;

        if (choice == "1")
        {
            LOGI("TEST", "Testing Audio Track Acquisition (Interactive)...");
            try
            {
                auto audioDevices = tm.ListDevices(LocalTrackManager::TrackType::Audio);

                std::cout << "\n[Audio Device List]\n";
                for (size_t i = 0; i < audioDevices.size(); ++i)
                {
                    std::cout << "[" << i << "] " << audioDevices[i] << "\n";
                }

                std::cout << "\nPress Enter to proceed with the default microphone (or just Enter to cancel): ";
                std::string dummy;
                std::getline(std::cin, dummy);

                if (audioDevices.empty())
                {
                    LOGE("TEST", "No audio devices available.");
                    continue;
                }

                selected_track = tm.GetTrack(LocalTrackManager::TrackType::Audio, 0);
                if (!selected_track)
                {
                    LOGE("TEST", "FAILURE: Failed to get audio track.");
                    continue;
                }
                std::ostringstream oss;
                oss << "SUCCESS: Audio track created. kind=" << selected_track->kind()
                    << ", id=" << selected_track->id();
                LOGI("TEST", oss.str().c_str());
                std::cout << "Audio track ready!\n";
                break; // 첫 성공 시 반환 준비
            }
            catch (const std::exception &e)
            {
                LOGE("TEST", (std::string("Exception during audio: ") + e.what()).c_str());
            }
        }
        else if (choice == "2")
        {
            LOGI("TEST", "Testing Video Track Acquisition (Interactive)...");
            try
            {
                auto videoDevices = tm.ListDevices(LocalTrackManager::TrackType::Video);

                std::cout << "\n[Video Device List]\n";
                for (size_t i = 0; i < videoDevices.size(); ++i)
                {
                    std::cout << "[" << i << "] " << videoDevices[i] << "\n";
                }

                std::cout << "\nEnter camera index. (Cancel: Enter)\n";
                int index = ReadInt(">>> index = ", 0, static_cast<int>(videoDevices.size()) - 1,
                                    /*allow_cancel=*/true, /*cancel_value=*/-1);
                if (index < 0)
                {
                    std::cout << "Canceled.\n";
                    continue;
                }

                selected_track = tm.GetTrack(LocalTrackManager::TrackType::Video, index);
                if (!selected_track)
                {
                    LOGE("TEST", "FAILURE: Failed to get video track.");
                    continue;
                }
                std::ostringstream oss;
                oss << "SUCCESS: Video track created. kind=" << selected_track->kind()
                    << ", id=" << selected_track->id();
                LOGI("TEST", oss.str().c_str());
                std::cout << "Video track ready!\n";
                break; // 첫 성공 시 반환 준비
            }
            catch (const std::exception &e)
            {
                LOGE("TEST", (std::string("Exception during video: ") + e.what()).c_str());
            }
        }
        else
        {
            std::cout << "Invalid selection.\n";
        }
    }

    LOGI("TEST", "--- Finished LocalTrackManager Interactive ---");

    return selected_track;
}

int main(int argc, char **argv)
{
    LocalTrackManager tm{};
    auto onClose = [](sio::client::close_reason reason)
    {
        std::cout << "[INFO] socket closed. reason = " << reason << std::endl;
        // reason 값은 enum, 예: close_reason_normal, close_reason_drop 등
    };

    // 인자: <serverUrl> <roomId> <userId>
    std::string serverUrl = (argc > 1) ? argv[1] : "https://test.coconutwaffle.org:7000";
    std::string roomId    = (argc > 2) ? argv[2] : "room-123";
    std::string userId    = (argc > 3) ? argv[3] : "user-42";

    LOGI("APP", "Starting client");
    LOGI("APP", "  serverUrl = " + serverUrl);
    LOGI("APP", "  roomId    = " + roomId);
    LOGI("APP", "  userId    = " + userId);

    try {

        // --- 콜백 등록 ---
        auto onDisconnect = [](const std::string& reason){
            LOGI("EVENT", "Disconnected: " + reason);
        };
        auto onGroupsUpdated = [](const json& groups){
            PRINT_JSON("Groups updated", groups);
        };
        auto onTransportState = [](const std::string& kind, const std::string& state){
            LOGI("TRANSPORT", kind + " -> " + state);
        };

        RoomClient client(serverUrl, 5000, onClose, onGroupsUpdated, onTransportState);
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
                {"limit",   20}
                // {"cursor", ...} 필요시 사용
            };
            LOGI("CHAT", "Fetching chat history...");
            json history = client.chatHistory(params);
            PRINT_JSON("chatHistory", history);
        }

        // --- 그룹 간단 테스트 (옵션) ---
        {
            LOGI("GROUP", "Creating group...");
            int newId = client.setGroup(/*groupId*/0, std::string("NULL"), std::string("NULL"));
            LOGI("GROUP", "Created group id = " + std::to_string(newId));

            // 잠깐 대기 후 삭제
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            LOGI("GROUP", "Deleting group id = " + std::to_string(newId));
            int deleted = client.delGroup(newId);
            LOGI("GROUP", "Deleted group id = " + std::to_string(deleted));
        }

        auto track = RunLocalTrackManagerInteractive(tm);
        if (track)
        {
            LOGI("MAIN", (std::string("Got track: kind=") + track->kind() + ", id=" + track->id()).c_str());
            auto pid = client.startProducing(track.get(), 300);
            std::string audioId = "NULL";
            int gid = client.setGroup(0, pid, audioId, 300);
            LOGI("set_group", "gruop = " + std::to_string(gid) + "  pid = " + pid);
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
    } catch (const std::exception& e) {
        LOGE("APP", e.what());
        return 1;
    }
    return 0;
}
