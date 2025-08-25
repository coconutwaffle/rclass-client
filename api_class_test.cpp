// test.cpp
#include <iostream>
#include <chrono>
#include <thread>
#include <string>
#include <iomanip>

#include "room_client.hpp"
#include <json.hpp>

using json = nlohmann::json;



static void print_json(const std::string& title, const json& j) {
    LOGI("JSON", title + " = " + j.dump(2));
}

int main(int argc, char** argv) {
    auto onClose = [](sio::client::close_reason reason) {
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
            print_json("Groups updated", groups);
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
            print_json("chatSend result", sendRes);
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
            print_json("chatHistory", history);
        }

        // --- 그룹 간단 테스트 (옵션) ---
        {
            LOGI("GROUP", "Creating group...");
            int newId = client.setGroup(/*groupId*/0, /*videoId*/101, /*audioId*/201);
            LOGI("GROUP", "Created group id = " + std::to_string(newId));

            // 잠깐 대기 후 삭제
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            LOGI("GROUP", "Deleting group id = " + std::to_string(newId));
            int deleted = client.delGroup(newId);
            LOGI("GROUP", "Deleted group id = " + std::to_string(deleted));
        }

        // 이벤트 로그 확인을 위해 잠깐 대기
        std::this_thread::sleep_for(std::chrono::milliseconds(300));

        // --- 종료 ---
        LOGI("APP", "Leaving room...");
        client.leave();
        LOGI("APP", "Bye.");
    } catch (const std::exception& e) {
        LOGE("APP", e.what());
        return 1;
    }
    return 0;
}
