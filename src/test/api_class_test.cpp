// main entry point for api tests
#include <iostream>
#include <string>
#include <limits>
#include <memory>

#include "room/room_client.hpp"
#include "log.hpp"
#include "track_manager/LocalTrackManager.hpp"
#include "eye_detector/detect_eyes.hpp"
#include "test/api_tests.hpp"

#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <locale>
#include <codecvt>

inline void wait(const std::string &message = "Press Enter to continue...")
{
    std::cout << message;
    std::cout.flush();

    // 입력 버퍼 비우고 Enter 입력 기다림
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
}
int room_test(int argc, char* argv[]) {

    EyesDetector::Settings settings;
    auto detector = std::make_shared<EyesDetector>(settings);
    LocalTrackManager &tm = LocalTrackManager::Instance();

    auto onClose = [](CloseReason reason)
    {
        using CR = CloseReason;
        std::string reasonStr;
        switch (reason)
        {
            case CR::Normal:  reasonStr = "Normal"; break;
            case CR::Drop:    reasonStr = "Drop"; break;
            default:          reasonStr = "Unknown"; break;
        }

        std::cout << "[INFO] socket closed. reason = " << reasonStr << std::endl;
    };

    // 인자: <serverUrl> <roomId> <userId>
    std::string serverUrl = (argc > 1) ? argv[1] : "https://test.coconutwaffle.org:7000";
    std::string roomId = (argc > 2) ? argv[2] : "asdf";
    std::string userId = (argc > 3) ? argv[3] : "test";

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
        auto onTransportState = [](const std::string &kind, const std::string &state)
        {
            LOGI("TRANSPORT", kind + " -> " + state);
        };
        auto onChatRecv = [](const rclass::ChatMessage &msg)
        {
            std::cout << "[EVENT] Chat received from " << msg.from << ": " << msg.msg << std::endl;
        };
        auto onGroupCreate = [](const rclass::GroupUpdateData &data)
        {
            std::cout << "[EVENT] Group created: " << data.groupId << std::endl;
        };
        auto onGroupEdit = [](const rclass::GroupUpdateData &data)
        {
            std::cout << "[EVENT] Group edited: " << data.groupId << std::endl;
        };
        auto onGroupDelete = [](int groupId)
        {
            std::cout << "[EVENT] Group deleted: " << groupId << std::endl;
        };

        rclass::Callbacks cbs;
        cbs.onClose = onClose;
        cbs.onChatRecved = onChatRecv;
        cbs.onTransportState = onTransportState;
        cbs.onGroupCreate = onGroupCreate;
        cbs.onGroupEdit = onGroupEdit;
        cbs.onGroupDelete = onGroupDelete;
        auto client = RoomClient::create(serverUrl, 5000, cbs);
        
        // --- 로그인 및 출석 테스트 ---
        try{
            client->login(userId, userId);
            //RunClassRoomAttendanceTest(client);
        } catch(const std::exception &loginerror) {
            LOGE("login", loginerror.what());
        }

        // --- 룸 조인 ---
        LOGI("JOIN", "Joining room...");
        bool isCreator = false;
        client->join(roomId, userId, isCreator);
        LOGI("JOIN", "Joined.");

        // --- 기능별 테스트 실행 ---
        TestChat(*client.get(), roomId);
        TestGroups(*client.get());
        TestMediaProduction(*client.get(), tm);
        TestLogging(*client.get());

        // --- 종료 ---
        wait();
        LOGI("APP", "Leaving room...");
        client->leave();
        LOGI("APP", "Bye.");
    }
    catch (const std::exception &e)
    {
        LOGE("APP", e.what());
        return 1;
    }
    return 0;
}

int main(int argc, char* argv[])
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    _setmode(_fileno(stdout), _O_TEXT);
    _setmode(_fileno(stderr), _O_TEXT);

    test_raw_frame();
    run_eye_detection();
    socket_test();
    room_test(argc, argv);
    return 0;
}