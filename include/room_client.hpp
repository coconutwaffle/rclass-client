#pragma once
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <functional>
#include <stdexcept>
#include <future>
#include <vector>
#include <optional>

#include <socket_request.hpp>
#include <detect_eyes.hpp>

#include <json.hpp>
#include <export_api.hpp>
#include <mediasoupclient.hpp>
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
        std::string name;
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
    struct ClassInfoData {
        std::string creator;
        int64_t lesson_start;
        int64_t lesson_end;
        bool tooEarly;
        int64_t early_open_time;
    };

    struct ClassData {
        std::string classId;
        std::string class_name;
        bool alive;
        std::string creator_id;
        double min_part;
        int max_noappear;
        int start_late;
        int early_exit;
    };

    struct LessonTime {
        std::string lesson_time_id;
        std::string timezone;
        int early_open_window;
        int week_start;
        int week_end;
        int start_wday;
        int end_wday;
        json start;
        json end;
    };

    // --- Class 업데이트 구조체 ---
    struct ClassUpdate {
        std::optional<std::string> class_name;
        std::optional<double>      min_part;
        std::optional<int64_t>     max_noappear;
        std::optional<int64_t>     start_late;
        std::optional<int64_t>     early_exit;
        std::optional<bool>        alive;
    };

    // --- LessonTime 업데이트 구조체 ---
    struct LessonTimeUpdate {
        std::optional<std::string> startWeekday;
        std::optional<std::string> startTime;
        std::optional<std::string> endWeekday;
        std::optional<std::string> endTime;
        std::optional<std::string> timezone;
        std::optional<int>         early_open_window;
    };
    struct UpdateEvent {
        std::string id;     // classId 또는 lessonTimeId
        std::string action; // "create" | "edit" | "delete"
        nlohmann::json data; // 서버에서 보낸 부가 데이터
    };

    // ===== RoomInfo =====
    struct RoomInfo {
        std::string room_id;
        std::string class_name;
        std::string creator_name;
        std::string status;   // waiting / ongoing / finished
        int64_t session_no;
        int64_t lesson_start;
        int64_t lesson_end;
    };
    struct RoomListResponse {
        std::vector<RoomInfo> data;
        int total = 0;
        int limit = 0;
        int offset = 0;
        int start = 0;
        int end = 0;
    };

    // === 한 수업에 대한 출결 결과 ===
    struct MyAttendanceRecord {
        RoomInfo room_info;
        AttendanceResult result;
    };
    struct AttendanceUpdateResult {
        std::string room_id;
        std::string attendee_id;
        std::string status;
        std::string reason;
        bool guest = false;
        std::string updated_at;
    };

    // === 전체 조회 결과 ===
    struct MyAttendanceResponse {
        int limit = 0;
        int total_count = 0;
        std::vector<MyAttendanceRecord> records;
    };

    // --- 콜백 타입 정의 ---
    using ChatReceivedCallback  = std::function<void(const ChatMessage&)>;
    using TransportCallback     = std::function<void(const TransportKind&, const std::string&)>;
    using CloseCallback         = std::function<void(CloseReason)>;
    using GroupCreateCallback   = std::function<void(const GroupUpdateData&)>;
    using GroupEditCallback     = std::function<void(const GroupUpdateData&)>;
    using GroupDeleteCallback   = std::function<void(int groupId)>;
    using LogComplCallback      = std::function<void(const json &)>;
    using LessonStarted         = std::function<void(const uint64_t)>;
    using LessonEnded           = std::function<void(const uint64_t, const uint64_t)>;
    using AttendanceChecked     = std::function<void(const LessonAttendance &)>;
    using ClassEventCallback     = std::function<void(const UpdateEvent&)>;
    using ClassTimeEventCallback = std::function<void(const UpdateEvent&)>;
    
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
        ClassEventCallback     onClassEvent;
        ClassTimeEventCallback onClassTimeEvent;

        Callbacks()
            : onChatRecved([](const ChatMessage&) {}),
              onTransportState([](const TransportKind&, const std::string&) {}),
              onClose([](CloseReason) {}),
              onGroupCreate([](const GroupUpdateData&){}),
              onGroupEdit([](const GroupUpdateData&){}),
              onGroupDelete([](int){}),
              onLogCompl([](const json&) {}),
              onLessonStart([](const uint64_t) {}),
              onLessonEnd([](const uint64_t, const uint64_t) {}),
              onAttendanceChecked([](const LessonAttendance&) {}),
              onClassEvent([](const UpdateEvent&){}),
              onClassTimeEvent([](const UpdateEvent&){})
        {}
    };

    explicit RoomClient(const std::string& base_url,
                        int connectTimeoutMs = 5000,
                        const Callbacks& callbacks = Callbacks{});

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

    std::future<void> OnConnect(mediasoupclient::Transport* transport, const nlohmann::json& dtlsParameters) override;
    void OnConnectionStateChange(mediasoupclient::Transport* transport, const std::string& connectionState) override;
    std::future<std::string> OnProduce(mediasoupclient::SendTransport* transport, const std::string& kind, nlohmann::json rtpParameters, const nlohmann::json& appData) override;
    std::future<std::string> OnProduceData(mediasoupclient::SendTransport* transport, const nlohmann::json& sctpStreamParameters, const std::string& label, const std::string& protocol, const nlohmann::json& appData) override;
    void OnTransportClose(mediasoupclient::Producer* producer) override;
    void OnTransportClose(mediasoupclient::Consumer* consumer) override;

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
    mediasoupclient::PeerConnection::Options opts;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::ChatMessage, seq, msgId, msg, mode, from, send_to)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::GroupUpdateData, groupId, video_id, audio_id, clientId)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::AttendanceResult,
    status, reason, guest, detail, per_block, name
)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::LessonAttendance,
    lesson_start, lesson_end, results
)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomClient::ClassInfoData, creator, lesson_start, lesson_end, tooEarly, early_open_time)

inline void to_json(nlohmann::json& j, const RoomClient::RoomInfo& r)
{
    j = nlohmann::json::object();
    j["room_id"]      = r.room_id;
    j["class_name"]   = r.class_name;
    j["creator_name"] = r.creator_name;
    j["status"]       = r.status;
    j["session_no"]   = r.session_no;
    j["lesson_start"] = r.lesson_start;
    j["lesson_end"]   = r.lesson_end;
}

inline void from_json(const nlohmann::json& j, RoomClient::RoomInfo& r)
{
    r.room_id      = j.at("room_id").get<std::string>();
    r.class_name   = j.at("class_name").get<std::string>();
    r.creator_name = j.at("creator_name").get<std::string>();
    r.status       = j.at("status").get<std::string>();

    auto parseInt64 = [](const nlohmann::json& v) -> int64_t {
        if (v.is_string()) {
            try {
                return std::stoll(v.get<std::string>());
            } catch (...) {
                return 0;
            }
        } else if (v.is_number_integer()) {
            return v.get<int64_t>();
        } else if (v.is_number_unsigned()) {
            return static_cast<int64_t>(v.get<uint64_t>());
        }
        return 0;
    };

    if (j.contains("lesson_start")) r.lesson_start = parseInt64(j["lesson_start"]);
    if (j.contains("lesson_end"))   r.lesson_end   = parseInt64(j["lesson_end"]);
    if (j.contains("session_no"))   r.session_no   = parseInt64(j["session_no"]);
}

inline void to_json(nlohmann::json& j, const RoomClient::RoomListResponse& r)
{
    j = nlohmann::json::object();
    j["data"]   = r.data;
    j["total"]  = r.total;
    j["limit"]  = r.limit;
    j["offset"] = r.offset;
    j["start"]  = r.start;
    j["end"]    = r.end;
}


inline void from_json(const nlohmann::json& j, RoomClient::RoomListResponse& r)
{
    if (j.contains("data") && j["data"].is_array()) {
        r.data = j["data"].get<std::vector<RoomClient::RoomInfo>>();
    }

    auto parseInt = [](const nlohmann::json& v) -> int {
        if (v.is_string()) return std::stoi(v.get<std::string>());
        if (v.is_number_integer()) return v.get<int>();
        if (v.is_number_unsigned()) return static_cast<int>(v.get<uint64_t>());
        return 0;
    };

    if (j.contains("total"))  r.total  = parseInt(j["total"]);
    if (j.contains("limit"))  r.limit  = parseInt(j["limit"]);
    if (j.contains("offset")) r.offset = parseInt(j["offset"]);
    if (j.contains("start"))  r.start  = parseInt(j["start"]);
    if (j.contains("end"))    r.end    = parseInt(j["end"]);
}


// MyAttendanceRecord
inline void to_json(json& j, const RoomClient::MyAttendanceRecord& m) {
    j = json{
        {"room_info", m.room_info},
        {"result", m.result}
    };
}

inline void from_json(const json& j, RoomClient::MyAttendanceRecord& m) {
    j.at("room_info").get_to(m.room_info);
    j.at("result").get_to(m.result);
}

// MyAttendanceResponse
inline void to_json(json& j, const RoomClient::MyAttendanceResponse& r) {
    j = json{
        {"limit", r.limit},
        {"total_count", r.total_count},
        {"records", r.records}
    };
}

inline void from_json(const json& j, RoomClient::MyAttendanceResponse& r) {
    if (j.contains("limit")) j.at("limit").get_to(r.limit);
    if (j.contains("total_count")) j.at("total_count").get_to(r.total_count);
    if (j.contains("records")) j.at("records").get_to(r.records);
}

inline void from_json(const nlohmann::json& j, RoomClient::LessonTime& lt) {
    j.at("lesson_time_id").get_to(lt.lesson_time_id);
    j.at("timezone").get_to(lt.timezone);

    // early_open_window: 문자열 또는 숫자 대응
    if (j.contains("early_open_window")) {
        if (j["early_open_window"].is_string()) {
            lt.early_open_window = std::stoi(j["early_open_window"].get<std::string>());
        } else if (j["early_open_window"].is_number_integer()) {
            lt.early_open_window = j["early_open_window"].get<int>();
        } else {
            lt.early_open_window = 0; // fallback
        }
    }

    j.at("week_start").get_to(lt.week_start);
    j.at("week_end").get_to(lt.week_end);

    // week_day 값이 없을 수도 있으니 안전하게
    if (j.contains("start_wday") && j["start_wday"].is_number_integer())
        lt.start_wday = j["start_wday"].get<int>();
    else
        lt.start_wday = 0;

    if (j.contains("end_wday") && j["end_wday"].is_number_integer())
        lt.end_wday = j["end_wday"].get<int>();
    else
        lt.end_wday = 0;

    if (j.contains("start"))
        lt.start = j["start"];
    if (j.contains("end"))
        lt.end = j["end"];
}

inline void to_json(nlohmann::json& j, const RoomClient::LessonTime& lt) {
    j = nlohmann::json{
        {"lesson_time_id", lt.lesson_time_id},
        {"timezone", lt.timezone},
        {"early_open_window", lt.early_open_window},
        {"week_start", lt.week_start},
        {"week_end", lt.week_end},
        {"start_wday", lt.start_wday},
        {"end_wday", lt.end_wday},
        {"start", lt.start},
        {"end", lt.end}
    };
}

inline void to_json(nlohmann::json& j, const RoomClient::ClassData& c)
{
    j = nlohmann::json{
        {"class_id",    c.classId},
        {"class_name",  c.class_name},
        {"alive",       c.alive},
        {"creator_id",  c.creator_id},
        {"min_part",    c.min_part},
        {"max_noappear",c.max_noappear},
        {"start_late",  c.start_late},
        {"early_exit",  c.early_exit}
    };
}

inline void from_json(const nlohmann::json& j, RoomClient::ClassData& c)
{
    c.classId   = j.at("class_id").get<std::string>();
    c.class_name = j.at("class_name").get<std::string>();
    c.alive      = j.at("alive").get<bool>();
    c.creator_id = j.at("creator_id").get<std::string>();
    c.min_part   = j.at("min_part").get<double>();

    auto parseInt = [](const nlohmann::json& v) -> int {
        if (v.is_string()) return std::stoi(v.get<std::string>());
        if (v.is_number_integer()) return v.get<int>();
        if (v.is_number_unsigned()) return static_cast<int>(v.get<uint64_t>());
        throw nlohmann::json::type_error::create(302, "expected int or string number", nullptr);
    };

    c.max_noappear = parseInt(j.at("max_noappear"));
    c.start_late   = parseInt(j.at("start_late"));
    c.early_exit   = parseInt(j.at("early_exit"));
}

inline void to_json(nlohmann::json& j, const RoomClient::ClassUpdate& v) {
    j = nlohmann::json::object();
    if (v.class_name)     j["class_name"]    = *v.class_name;
    if (v.min_part)       j["min_part"]      = *v.min_part;
    if (v.max_noappear)   j["max_noappear"]  = *v.max_noappear;
    if (v.start_late)     j["start_late"]    = *v.start_late;
    if (v.early_exit)     j["early_exit"]    = *v.early_exit;
    if (v.alive)          j["alive"]         = *v.alive;
}

inline void from_json(const nlohmann::json& j, RoomClient::ClassUpdate& v) {
    v.class_name   = j.contains("class_name")   && !j.at("class_name").is_null()   ? std::optional<std::string>(j.at("class_name").get<std::string>())   : std::nullopt;
    v.min_part     = j.contains("min_part")     && !j.at("min_part").is_null()     ? std::optional<double>(j.at("min_part").get<double>())               : std::nullopt;
    v.max_noappear = j.contains("max_noappear") && !j.at("max_noappear").is_null() ? std::optional<int64_t>(j.at("max_noappear").get<int64_t>())         : std::nullopt;
    v.start_late   = j.contains("start_late")   && !j.at("start_late").is_null()   ? std::optional<int64_t>(j.at("start_late").get<int64_t>())           : std::nullopt;
    v.early_exit   = j.contains("early_exit")   && !j.at("early_exit").is_null()   ? std::optional<int64_t>(j.at("early_exit").get<int64_t>())           : std::nullopt;
    v.alive        = j.contains("alive")        && !j.at("alive").is_null()        ? std::optional<bool>(j.at("alive").get<bool>())                      : std::nullopt;
}

inline void to_json(nlohmann::json& j, const RoomClient::LessonTimeUpdate& v) {
    j = nlohmann::json::object();
    if (v.startWeekday)       j["startWeekday"]      = *v.startWeekday;
    if (v.startTime)          j["startTime"]         = *v.startTime;
    if (v.endWeekday)         j["endWeekday"]        = *v.endWeekday;
    if (v.endTime)            j["endTime"]           = *v.endTime;
    if (v.timezone)           j["timezone"]          = *v.timezone;
    if (v.early_open_window)  j["early_open_window"] = *v.early_open_window;
}

inline void from_json(const nlohmann::json& j, RoomClient::LessonTimeUpdate& v) {
    v.startWeekday      = j.contains("startWeekday")      && !j.at("startWeekday").is_null()      ? std::optional<std::string>(j.at("startWeekday").get<std::string>()) : std::nullopt;
    v.startTime         = j.contains("startTime")         && !j.at("startTime").is_null()         ? std::optional<std::string>(j.at("startTime").get<std::string>())    : std::nullopt;
    v.endWeekday        = j.contains("endWeekday")        && !j.at("endWeekday").is_null()        ? std::optional<std::string>(j.at("endWeekday").get<std::string>())   : std::nullopt;
    v.endTime           = j.contains("endTime")           && !j.at("endTime").is_null()           ? std::optional<std::string>(j.at("endTime").get<std::string>())      : std::nullopt;
    v.timezone          = j.contains("timezone")          && !j.at("timezone").is_null()          ? std::optional<std::string>(j.at("timezone").get<std::string>())     : std::nullopt;
    v.early_open_window = j.contains("early_open_window") && !j.at("early_open_window").is_null() ? std::optional<int>(j.at("early_open_window").get<int>())            : std::nullopt;
}

inline void from_json(const json& j, RoomClient::AttendanceUpdateResult& v)
{
    j.at("room_id").get_to(v.room_id);
    j.at("attendee_id").get_to(v.attendee_id);
    j.at("status").get_to(v.status);
    j.at("reason").get_to(v.reason);

    if (j.contains("guest"))
        j.at("guest").get_to(v.guest);
    if (j.contains("updated_at"))
        j.at("updated_at").get_to(v.updated_at);
}

inline void to_json(json& j, const RoomClient::AttendanceUpdateResult& v)
{
    j = json{
        {"room_id", v.room_id},
        {"attendee_id", v.attendee_id},
        {"status", v.status},
        {"reason", v.reason},
        {"guest", v.guest},
        {"updated_at", v.updated_at}
    };
}