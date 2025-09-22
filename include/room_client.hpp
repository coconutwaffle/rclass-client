#pragma once
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <functional>
#include <stdexcept>
#include <future>
#include <vector>

#include <socket_request.hpp>
#include <detect_eyes.hpp>

//from mediasoup
#include <json.hpp>
#include <mediasoupclient.hpp>

#include <export_api.hpp>

class EXPORT_API RoomClient
    : public mediasoupclient::SendTransport::Listener,
      public mediasoupclient::RecvTransport::Listener,
      public mediasoupclient::Producer::Listener,
      public mediasoupclient::Consumer::Listener
{
public:
    using json = nlohmann::json;
    using TransportKind = std::string;

    // --- 데이터 구조체 정의 ---
    struct ChatMessage {
        int seq;
        std::string msgId;
        std::string msg;
        std::string mode;
        std::string from;
        json send_to;
    };

    struct GroupUpdateData {
        int groupId;
        std::string video_id;
        std::string audio_id;
        std::string clientId;
    };

    // ===== AttendanceResult =====
    struct AttendanceResult {
        std::string status;   // "present" | "late" | "early_exit" | "absent"
        std::string reason;
        bool guest = false;
        EyesDetector::Summary detail;
        std::vector<EyesDetector::BlockAgg> per_block;  // ← 재사용
    };

    // ===== LessonAttendance =====
    struct LessonAttendance {
        uint64_t lesson_start = 0;
        uint64_t lesson_end   = 0;
        std::map<std::string, AttendanceResult> results; // key: clientId
    };
    // --- 콜백 타입 정의 ---
    using ChatReceivedCallback  = std::function<void(const ChatMessage&)>;
    using TransportCallback     = std::function<void(const TransportKind&, const std::string&)>;
    using CloseCallback         = std::function<void(sio::client::close_reason const&)>;
    using GroupCreateCallback   = std::function<void(const GroupUpdateData&)>;
    using GroupEditCallback     = std::function<void(const GroupUpdateData&)>;
    using GroupDeleteCallback   = std::function<void(int groupId)>;
    using LogComplCallback      = std::function<void(const json &)>;
    using LessonStarted         = std::function<void(const uint64_t)>;
    using LessonEnded           = std::function<void(const uint64_t, const uint64_t)>;
    using AttendanceChecked     = std::function<void(const LessonAttendance &)>;
    struct Callbacks {
        ChatReceivedCallback  onChatRecved;
        TransportCallback     onTransportState;
        CloseCallback         onClose;
        GroupCreateCallback   onGroupCreate;
        GroupEditCallback     onGroupEdit;
        GroupDeleteCallback   onGroupDelete;
        LogComplCallback      onLogCompl;
        LessonStarted         onLessonStart;
        LessonEnded           onLessonEnd;
        AttendanceChecked     onAttendanceChecked;

        Callbacks()
            : onChatRecved([](const ChatMessage&) {}),
              onTransportState([](const TransportKind&, const std::string&) {}),
              onClose([](sio::client::close_reason const&) {}),
              onGroupCreate([](const GroupUpdateData&){}),
              onGroupEdit([](const GroupUpdateData&){}),
              onGroupDelete([](int){}),
              onLogCompl([](const json&) {}),
              onLessonStart([](const uint64_t) {}),
              onLessonEnd([](const uint64_t, const uint64_t) {}),
              onAttendanceChecked([](const LessonAttendance&) {})
        {}
    };

    explicit RoomClient(const std::string& base_url,
                        int connectTimeoutMs = 5000,
                        const Callbacks& callbacks = Callbacks{});

    ~RoomClient();

    void login(const std::string& id, const std::string& pwd, int timeoutMs = 8000);
    void createRoom(const std::string& roomId, int timeoutMs = 8000);
    void join(const std::string& roomId, const std::string& userId, bool &isCreator, int timeoutMs = 8000);
    void lessonStart(int timeoutMs = 8000);
    void lessonEnd(int timeoutMs = 8000);
    std::string lessonState(int timeoutMs = 8000);
    void logBackup(const json& log, int timeoutMs = 8000);
    void logComplete(const json& log, int timeoutMs = 8000);
    void getAttendanceResult(json &j);
    void attendanceOverride(const std::string& studentId, const std::string& status, const std::string &reason, int timeoutMs = 8000);
    void attendanceOverride(const std::string& studentId, const std::string& status, int timeoutMs = 8000);
    std::string startProducing(rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track, int timeoutMs = 8000);
    void stopProducing(const std::string& producerId);

    mediasoupclient::Consumer* consume(const std::string& producerId, const std::string& kind, int timeoutMs = 8000);
    void closeConsumer(const std::string& id);
    void leave(int timeoutMs = 8000);

    json chatSend(const std::string& msg, const std::string& mode, const json& send_to, int timeoutMs = 8000);
    json chatHistory(const int start_seq, const int end_seq, int timeoutMs = 8000);
    int setGroup(int groupId, const std::string &videoId, const std::string &audioId, int timeoutMs = 8000);
    int delGroup(int groupId, int timeoutMs = 8000);
    std::vector<GroupUpdateData> getGroups(int timeoutMs = 8000);
    json getOnlineUsers(int timeoutMs = 8000);

    std::future<void> OnConnect(mediasoupclient::Transport* transport, const nlohmann::json& dtlsParameters) override;
    void OnConnectionStateChange(mediasoupclient::Transport* transport, const std::string& connectionState) override;
    std::future<std::string> OnProduce(mediasoupclient::SendTransport* transport, const std::string& kind, nlohmann::json rtpParameters, const nlohmann::json& appData) override;
    std::future<std::string> OnProduceData(mediasoupclient::SendTransport* transport, const nlohmann::json& sctpStreamParameters, const std::string& label, const std::string& protocol, const nlohmann::json& appData) override;
    void OnTransportClose(mediasoupclient::Producer* producer) override;
    void OnTransportClose(mediasoupclient::Consumer* consumer) override;

private:
    void createTransports(int timeoutMs);

private:
    Callbacks callbacks_;
    std::unique_ptr<SioRequester> requester;
    std::unique_ptr<mediasoupclient::Device> device;
    std::unique_ptr<mediasoupclient::SendTransport> sendTransport;
    std::unique_ptr<mediasoupclient::RecvTransport> recvTransport;
    std::unordered_map<std::string, std::unique_ptr<mediasoupclient::Producer>> producers;
    std::unordered_map<std::string, rtc::scoped_refptr<webrtc::MediaStreamTrackInterface>> producerTracks;
    std::unordered_map<std::string, std::unique_ptr<mediasoupclient::Consumer>> consumers;
    std::unordered_set<int> localGroups;
    uint64_t fake_id_seq_ {0};
    std::string currentRoomId;
    std::string currentUserId;
    std::atomic<bool> need_init{true};
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::ChatMessage, seq, msgId, msg, mode, from, send_to)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::GroupUpdateData, groupId, video_id, audio_id, clientId)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::AttendanceResult,
    status, reason, guest, detail, per_block
)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::LessonAttendance,
    lesson_start, lesson_end, results
)