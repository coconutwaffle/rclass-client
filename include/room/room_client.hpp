#pragma once
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <future>
#include <vector>
#include <optional>
#include <atomic>

#include <export_api.hpp>
#include <room/RoomType.hpp>

namespace rtc {
    template<typename T> class scoped_refptr;
}

namespace webrtc {
    class MediaStreamTrackInterface;
}
namespace mediasoupclient {
    class Transport;
    class SendTransport;
    class RecvTransport;
    class Producer;
    class Consumer;
    class Device;
    class PeerConnection;
}
namespace rclass {
class mediasoupListener;

webrtc::MediaStreamTrackInterface* get_track(mediasoupclient::Consumer* consumer);
class EXPORT_API RoomClient
    :  public std::enable_shared_from_this<RoomClient>
{
public:
    static std::shared_ptr<RoomClient> create(const std::string& base_url,
                        int connectTimeoutMs = 5000,
                        const Callbacks& callbacks = Callbacks{}) {
        auto instance = std::shared_ptr<RoomClient>(new RoomClient(base_url,connectTimeoutMs, callbacks));
        instance->init();
        return instance;
    }
    ~RoomClient();
    json creatAccount(const std::string& id, const std::string&name, const std::string&pwd, int timeoutMs = 8000);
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

    // --- Class 관련 ---
    void createClass(const std::string& roomId, int timeoutMs = 8000);
    void editClass(const std::string& classId, const ClassUpdate& updates, int timeoutMs = 8000);
    void deleteClass(const std::string& classId, bool hard = false, int timeoutMs = 8000);
    ClassInfoData classInfo(const std::string& roomName, int timeoutMs = 8000);
    std::vector<ClassData> listClasses(bool includeDead = false, int timeoutMs = 8000);

    // --- Room 관련 ---  (Class 관련 아래에 추가)
    RoomListResponse listRoomsByClass(const std::string& classId,
                                        int limit = 20,
                                        int offset = 0,
                                        int timeoutMs = 8000);

    // --- Attendance 관련 ---
    json getAttendanceResults(const std::string& roomId,
                                                    int timeoutMs = 8000);
    MyAttendanceResponse getMyAttendance(
        int limit = 20,
        std::optional<uint64_t> start = std::nullopt,
        std::optional<uint64_t> end = std::nullopt,
        int timeoutMs = 8000
    );
    AttendanceUpdateResult updateAttendanceResult(
        const std::string& roomId,
        const std::string& attendeeId,
        const std::string& status,
        const std::string& reason = "",
        bool guest = false,
        int timeoutMs = 8000);
    // --- LessonTime 관련 ---
    LessonTime addClassTime(const std::string& classId,
                            const std::string& startWeekday,
                            const std::string& startTime,
                            const std::string& endWeekday,
                            const std::string& endTime,
                            const std::string& timezone,
                            int early_open_window = 3600000,
                            int timeoutMs = 8000);
    LessonTime editClassTime(std::string lesson_time_id, const LessonTimeUpdate& updates, int timeoutMs = 8000);
    void deleteClassTime(std::string lesson_time_id, int timeoutMs = 8000);
    std::vector<LessonTime> listClassTime(const std::string& classId, int timeoutMs = 8000);

private:
    friend class mediasoupListener;
    void init();
    explicit RoomClient(const std::string& base_url,
                        int connectTimeoutMs = 5000,
                        const Callbacks& callbacks = Callbacks{});
    friend class mediasoupListener;

    void createTransports(int timeoutMs);

    struct Impl;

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
    std::unique_ptr<mediasoupListener> listner;
    std::unique_ptr<Impl> imp{};
};
}