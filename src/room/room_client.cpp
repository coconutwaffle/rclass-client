#include <sstream>
#include <atomic>

#include <mediasoupclient.hpp>

#include <room/room_client.hpp>
#include <log.hpp>
#include <track_manager/LocalTrackManager.hpp>

namespace rclass {
    webrtc::MediaStreamTrackInterface* get_track(mediasoupclient::Consumer* consumer) {
        return consumer->GetTrack();
    }
}

using namespace mediasoupclient;
using namespace rclass;
class rclass::mediasoupListener
    : public mediasoupclient::SendTransport::Listener,
      public mediasoupclient::RecvTransport::Listener,
      public mediasoupclient::Producer::Listener,
      public mediasoupclient::Consumer::Listener
{
public:
    mediasoupListener(std::weak_ptr<RoomClient> parent): parent_(std::move(parent)) {}
    
    std::future<void> OnConnect(Transport* transport, const nlohmann::json& dtlsParameters) {
        LOGI("RoomClient", "OnConnect(transportId: " << transport->GetId() << ")");
        
        std::promise<void> promise;
        auto p = parent_.lock();
        if (!p) {
            LOGW("RoomClient", "OnConnect called but parent already destroyed.");
            promise.set_value(); // 그냥 완료된 future 반환
            return promise.get_future();
        }
        try {
            p->requester->request("connect_transport", {
                {"transportId", transport->GetId()},
                {"dtlsParameters", dtlsParameters}
            }).get();
            promise.set_value();
        } catch (const std::exception& e) {
            LOGE("RoomClient", "OnConnect() failed: " << e.what());
            promise.set_exception(std::current_exception());
        }
        return promise.get_future();
    }

    void OnConnectionStateChange(Transport* transport, const std::string& connectionState) {
        auto p = parent_.lock();
        if(!p) {
            return;
        }
        std::stringstream ss;
        ss << "OnConnectionStateChange(transportId: " << transport->GetId() << ", state: " << connectionState << ")";
        LOGI("RoomClient", ss.str());

        if (transport == p->sendTransport.get()) {
            p->callbacks_.onTransportState("send", connectionState);
        } else if (transport == p->recvTransport.get()) {
            p->callbacks_.onTransportState("recv", connectionState);
        }
    }

    std::future<std::string> OnProduce(SendTransport* transport, const std::string& kind, nlohmann::json rtpParameters, const nlohmann::json& appData) {
        std::stringstream ss;
        ss << "OnProduce(transportId: " << transport->GetId() << ", kind: " << kind << ")";
        LOGI("RoomClient", ss.str());
        
        std::promise<std::string> promise;
        
        auto p = parent_.lock();
        if(!p) {
            promise.set_value(std::string(""));
            return promise.get_future();
        }

        try {
            json resp = p->requester->request("produce", {
                {"transportId", transport->GetId()},
                {"kind", kind},
                {"rtpParameters", rtpParameters},
                {"appData", appData}
            }).get();
            promise.set_value(resp.value("id", ""));
        } catch (const std::exception& e) {
            LOGE("RoomClient", "OnProduce() failed: " << e.what());
            promise.set_exception(std::current_exception());
        }
        return promise.get_future();
    }

    std::future<std::string> OnProduceData(SendTransport* transport, const nlohmann::json& sctpStreamParameters, const std::string& label, const std::string& protocol, const nlohmann::json& appData) {
        LOGI("RoomClient", "OnProduceData(transportId: " << transport->GetId() << ")");
        
        std::promise<std::string> promise;
        auto p = parent_.lock();
        if(!p) {
            promise.set_value(std::string(""));
            return promise.get_future();
        }

        try {
            // This part is not implemented in the server-side logic of this example.
            // For now, returning an empty ID.
            promise.set_value("");
        } catch (const std::exception& e) {
            LOGE("RoomClient", "OnProduceData() failed: " << e.what());
            promise.set_exception(std::current_exception());
        }
        return promise.get_future();
    }

    void OnTransportClose(Producer* producer) {
        auto p = parent_.lock();
        if(!p) {
            return;
        }
        LOGI("RoomClient", "Producer's transport closed (producerId: " << producer->GetId() << ")");
        const std::string id = producer->GetId();
        p->producers.erase(id);
        p->producerTracks.erase(id); 
    }

    void OnTransportClose(Consumer* consumer) {
        auto p = parent_.lock();
        if(!p) {
            return;
        }
        LOGI("RoomClient", "Consumer's transport closed (consumerId: " << consumer->GetId() << ")");
        p->consumers.erase(consumer->GetId());
    }
private:
    std::weak_ptr<RoomClient> parent_;
};

struct RoomClient::Impl {
    mediasoupclient::PeerConnection::Options opts;
};
RoomClient::RoomClient(const std::string& base_url,
                       int connectTimeoutMs,
                       const Callbacks& callbacks)
    : callbacks_(callbacks)
{
    bool expected = true;
    if (need_init.compare_exchange_strong(expected, false))
    {
        mediasoupclient::Initialize();
    }
    requester = std::make_unique<SioRequester>(base_url, connectTimeoutMs,
        [this](CloseReason const& reason) {
            try {
                if (callbacks_.onClose) callbacks_.onClose(reason);
            } catch (...) {}
        });

    requester->on("update_group_one",
        [this](const json& j) {
            try {
                std::string mode = j.value("mode", "");
                int groupId = j.value("group_id", -1);

                if (mode == "create" || mode == "edit") {
                    const auto& dataJson = j.at("data");
                    GroupUpdateData data = dataJson.get<GroupUpdateData>();

                    if (mode == "create" && callbacks_.onGroupCreate) {
                        callbacks_.onGroupCreate(data);
                    } else if (mode == "edit" && callbacks_.onGroupEdit) {
                        callbacks_.onGroupEdit(data);
                    }
                } else if (mode == "delete" && callbacks_.onGroupDelete) {
                    callbacks_.onGroupDelete(groupId);
                }
            }
            catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing update_group_one: " << e.what());
            }
        });

    requester->on("chat_message",
        [this](const json& j) {
            try {
                ChatMessage msg = j.get<ChatMessage>();
                if (this->callbacks_.onChatRecved)
                    this->callbacks_.onChatRecved(msg);
            }
            catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing chat message: " << e.what());
            }
        });
    requester->on("log_all_complete",
        [this](const json& j) {
            LOGI("room client", "log_all_complete: " << j.dump());
            try {
                if(this->callbacks_.onLogCompl)
                    this->callbacks_.onLogCompl(j);
            } catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing log message: " << e.what());
            }
        });
    requester->on("lesson_started",
        [this](const json& j){
            LOGI("room client", "cb lesson started: " << j.dump());
            try {
                if(this->callbacks_.onLessonStart)
                {
                    if (j.contains("start_ts") && j["start_ts"].is_number_unsigned())
                    {
                        uint64_t ts = j["start_ts"].get<uint64_t>();
                        this->callbacks_.onLessonStart(ts);
                    }
                }
            } catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing log message: " << e.what());
            }
        });
    requester->on("lesson_ended",
        [this](const json& j) {
            LOGI("room client", "cb lesson ended: " << j.dump());
            try {
                if (this->callbacks_.onLessonEnd) {
                    if (j.contains("start_ts") && j.contains("end_ts") &&
                        j["start_ts"].is_number_unsigned() && j["end_ts"].is_number_unsigned()) {
                        
                        uint64_t startTs = j["start_ts"].get<uint64_t>();
                        uint64_t endTs   = j["end_ts"].get<uint64_t>();
                        this->callbacks_.onLessonEnd(startTs, endTs);
                    } else {
                        LOGE("RoomClient", "lesson_ended: missing or invalid start_ts/end_ts, payload=" << j.dump());
                    }
                }
            } catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing lesson_ended: " << e.what());
            }
        });
    requester->on("attendance_checked",
        [this](const json& j) {
            LOGI("room client", "cb attendance_checked: " << j.dump());
            try {
                if (this->callbacks_.onAttendanceChecked) {
                    LessonAttendance att = j.get<LessonAttendance>();
                    this->callbacks_.onAttendanceChecked(j);
                }
            } catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing lesson_ended: " << e.what());
            }
        });

    requester->on("class_updated",
        [this](const json& j) {
            LOGI("room client", "cb class_updated: " << j.dump());
            try {
                if (this->callbacks_.onClassEvent) {
                    UpdateEvent evt;
                    evt.id     = j.value("classId", "");
                    evt.action = j.value("action", "");
                    evt.data   = j.value("data", nlohmann::json{});
                    LOGI("RoomClient", "Parsed class_updated: id=" << evt.id << ", action=" << evt.action << ", data=" << evt.data.dump());
                    this->callbacks_.onClassEvent(evt);
                }
            } catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing class_updated: " << e.what());
            }
        });

    requester->on("class_time_updated",
        [this](const json& j) {
            LOGI("room client", "cb class_time_updated: " << j.dump());
            try {
                if (this->callbacks_.onClassTimeEvent) {
                    UpdateEvent evt;
                    // 서버에서 lessonTimeId 라고 보내니까 그대로 사용
                    if (j.contains("lessonTimeId"))
                        evt.id = j["lessonTimeId"].get<std::string>();
                    evt.action = j.value("action", "");
                    evt.data   = j.value("data", nlohmann::json{});
                    LOGI("RoomClient", "Parsed class_time_updated: id=" << evt.id << ", action=" << evt.action << ", data=" << evt.data.dump());
                    this->callbacks_.onClassTimeEvent(evt);
                }
            } catch (const std::exception& e) {
                LOGE("RoomClient", "Error parsing class_time_updated: " << e.what());
                LOGE("RoomClient", "Payload: " << j.dump());
            }
        });
    imp = std::make_unique<Impl>();
}

RoomClient::~RoomClient() {
    try { leave(); } catch (...) {}
    bool expected = false;
    if(need_init.compare_exchange_strong(expected, true))
    {
        Cleanup();
    }
}
void RoomClient::init() {
    auto self = shared_from_this();  // ✅ 이제 안전!
    std::cout << "RoomClient 초기화 완료. use_count = " << self.use_count() << "\n";
    listner = std::make_unique<mediasoupListener>(self);
}

void RoomClient::join(const std::string& roomId, const std::string& userId,  bool &isCreator, int timeoutMs) {
    if (roomId.empty() || userId.empty())
        throw std::invalid_argument("Room ID and User ID are required");

    json j = { {"roomId", roomId}, {"clientId", userId} };
    json joinResp = requester->request("join_room", j, timeoutMs).get();

    if (!joinResp.contains("rtpCapabilities"))
        throw std::runtime_error("join_room response missing 'rtpCapabilities'");

    json rtpCapabilities = joinResp["rtpCapabilities"];
    device = std::make_unique<Device>();
    imp->opts.config.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
    webrtc::PeerConnectionInterface::IceServer server;
    server.uri = "stun:stun.l.google.com:19302";
    imp->opts.config.servers.push_back(server);
    imp->opts.factory = LocalTrackManager::Instance().GetFactory().get();
    device->Load(rtpCapabilities, &imp->opts); //TODO turn serber setting;

    requester->request("store_rtp_capabilities",
        json{{"rtpCapabilities", device->GetRtpCapabilities()}}, timeoutMs).get();


    createTransports(timeoutMs);

    currentRoomId = roomId;
    currentUserId = userId;
    if (joinResp.contains("creator"))
    {
        if (joinResp.at("creator").is_boolean())
        {
            isCreator = joinResp.at("creator").get<bool>();
        } else
        {
            LOGE("room_client", "join_room pares error: "<< joinResp.at("creator").dump());
        }
    }
    // 초기 그룹 목록은 필요 시 getGroups()를 통해 별도 조회
    // json groupsJson = getGroups(timeoutMs);
}

std::string RoomClient::startProducing(rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track, int timeoutMs)
{
    if (!sendTransport)
        throw std::runtime_error("Send transport not initialized");
    if (!track)
        throw std::invalid_argument("Track is null");

    // webrtc 트랙 상태 확인 (kLive 상태 권장)
    auto state = track->state();
    if (state == webrtc::MediaStreamTrackInterface::TrackState::kEnded)
        throw std::runtime_error("Track has ended");
    // kLive/kInitializing 외 상태는 필요 시 더 제한하세요.

    // appData: 서버/디버깅에 유용한 메타를 보내둡니다.
    json appData = {
        { "kind", (track->kind() == webrtc::MediaStreamTrackInterface::kVideoKind ? "video" : "audio") },
        { "id",   track->id() },
        { "label", track->id() } // label이 따로 없을 수 있어 id 재사용
    };

    Producer* rawProducer = nullptr;

    try
    {
        // encodings(시뮬캐스트 등) / codecOptions이 없다면 nullptr
        rawProducer = sendTransport->Produce(
            /* Producer::Listener */ listner.get(),
            /* track               */ track.get(),
            /* RtpEncodingParameters */ nullptr,
            /* encodings           */ nullptr,
            /* codecOptions        */ nullptr,
            /* appData             */ appData
        );
    }
    catch (const std::exception& e)
    {
        LOGE("RoomClient", std::string("Produce() threw: ") + e.what());
        return "";
    }

    if (!rawProducer)
    {
        LOGE("RoomClient", "Failed to create producer");
        return "";
    }

    // caller 소유이므로 unique_ptr에 넣음
    auto producerId = rawProducer->GetId();
    producers[producerId] = std::unique_ptr<Producer>(rawProducer);
    producerTracks[producerId] = track;

    LOGI("RoomClient", std::string("Producer created: id=") + producerId +
                       ", kind=" + (track->kind() == webrtc::MediaStreamTrackInterface::kVideoKind ? "video" : "audio"));

    return producerId;
}

void RoomClient::stopProducing(const std::string& producerId) {
    auto it = producers.find(producerId);
    if (it != producers.end()) {
        it->second->Close();
        producers.erase(it);
        producerTracks.erase(producerId);
    }
}

Consumer* RoomClient::consume(const std::string& producerId,
                                              const std::string& kind, int timeoutMs) {
    if (!recvTransport) throw std::runtime_error("Recv transport not initialized");

    json params = {
        {"transportId", recvTransport->GetId()},
        {"producerId", producerId},
        {"rtpCapabilities", device->GetRtpCapabilities()}
    };
    json resp = requester->request("consume", params, timeoutMs).get();

    json rtpParameters = resp.at("rtpParameters");
    auto consumer = recvTransport->Consume(listner.get(), 
        resp.at("id"), 
        resp.at("producerId"), 
        resp.at("kind"), 
        &rtpParameters
    );

    if (!consumer) {
        throw std::runtime_error("Failed to create consumer");
    }
    
    auto consumerId = consumer->GetId();
    consumers[consumerId] = std::unique_ptr<Consumer>(consumer);
    requester->request("resume_consumer", json{{"consumerId", consumerId}}, timeoutMs).get();

    return consumer;
}

void RoomClient::closeConsumer(const std::string& id) {
    auto it = consumers.find(id);
    if (it != consumers.end()) {
        it->second->Close();
        consumers.erase(it);
    }
}

void RoomClient::leave(int timeoutMs) {
    for (auto it = localGroups.begin(); it != localGroups.end();) {
        int gid = *it;
        try { delGroup(gid, timeoutMs); } catch (...) {}
        it = localGroups.erase(it);
    }
    producers.clear();
    producerTracks.clear();
    consumers.clear();
    sendTransport.reset();
    recvTransport.reset();
    device.reset();
	Cleanup();

    if (requester) requester->close();
}

json RoomClient::chatSend(const std::string& msg, const std::string& mode,
                                      const json& send_to, int timeoutMs) {
    json payload = { {"msg", msg}, {"mode", mode}, {"send_to", send_to} };
    return requester->request("chat_send", payload, timeoutMs).get();
}

json RoomClient::chatHistory(const int start_seq, const int end_seq, int timeoutMs) {
    json params = { {"start_seq", start_seq}, {"end_seq", end_seq} };
    return requester->request("chat_history", params, timeoutMs).get();
}

int RoomClient::setGroup(int groupId, const std::string &videoId, const std::string &audioId, int timeoutMs) {
    json data = requester->request("set_group",
        json{{"groupId", groupId}, {"video_id", videoId}, {"audio_id", audioId}}, timeoutMs).get();
    int newId = data.value("groupId", -1);
    if (newId > 0) localGroups.insert(newId);
    return newId;
}

int RoomClient::delGroup(int groupId, int timeoutMs) {
    if (localGroups.find(groupId) == localGroups.end())
        throw std::runtime_error("Group ID not managed locally");
    json data = requester->request("del_group", json{{"groupId", groupId}}, timeoutMs).get();
    localGroups.erase(groupId);
    return data.value("deletedGroupId", -1);
}

std::vector<rclass::GroupUpdateData> RoomClient::getGroups(int timeoutMs) {
    try {
        json groupListJson = requester->request("get_groups", json::object(), timeoutMs).get();

        if (!groupListJson.contains("groups")) {
            LOGE("RoomClient", "'get_groups' response does not contain 'groups' key.");
            return {};
        }

        const auto& groupsNode = groupListJson.at("groups");
        if (!groupsNode.is_array()) {
            LOGE("RoomClient", "'groups' key in 'get_groups' response is not an array.");
            return {};
        }

        std::vector<GroupUpdateData> result;
        // 서버가 [key, value] 쌍의 배열을 반환하므로 수동으로 파싱합니다.
        for (const auto& item : groupsNode) {
            // 각 항목이 [id, object] 형태의 배열인지 확인합니다.
            if (item.is_array() && item.size() == 2 && item[1].is_object()) {
                // 실제 그룹 데이터는 두 번째 요소입니다.
                const auto& groupDataJson = item[1];
                result.push_back(groupDataJson.get<GroupUpdateData>());
            } else {
                LOGE("RoomClient", "Skipping malformed group item in response: " << item.dump());
            }
        }
        return result;

    } catch (const std::exception& e) {
        LOGE("RoomClient", "Failed to parse 'get_groups' response: " << e.what());
        return {}; // 예외 발생 시 빈 벡터 반환
    }
}

json RoomClient::getOnlineUsers(int timeoutMs) {
    return requester->request("get_online_users", json::object(), timeoutMs).get();
}

void RoomClient::createTransports(int timeoutMs) {
    if (!device) throw std::runtime_error("Device not loaded");
    // Create send transport
    {
        json params = requester->request("create_transport", {{"producing", true}, {"consuming", false}}, timeoutMs).get();
        sendTransport = std::unique_ptr<SendTransport>(
            device->CreateSendTransport(listner.get(),
                params.at("id"),
                params.at("iceParameters"),
                params.at("iceCandidates"),
                params.at("dtlsParameters"),
                params.at("sctpParameters"),
                &imp->opts
            )
        );
    }

    // Create recv transport
    {
        json params = requester->request("create_transport", {{"producing", false}, {"consuming", true}}, timeoutMs).get();
        recvTransport = std::unique_ptr<RecvTransport>(
            device->CreateRecvTransport(listner.get(),
                params.at("id"),
                params.at("iceParameters"),
                params.at("iceCandidates"),
                params.at("dtlsParameters"),
                params.at("sctpParameters"),
                &imp->opts
            )
        );
    }
}

void RoomClient::login(const std::string& id, const::std::string& pwd, int timeoutMs)
{
    json res = requester->request("login", {{"id", id}, {"pwd", pwd}}, timeoutMs).get();
    LOGI("login", res.dump());
}
void RoomClient::createRoom(const std::string&roomId, int timeoutMs)
{
    json res = requester->request("createRoom", {{"roomId", roomId}}, timeoutMs).get();
    LOGI("createroom", res.dump());
}

void RoomClient::lessonStart(int timeoutMs)
{
    json paylaod = {};
    json res = requester->request("lesson_start", paylaod, timeoutMs).get();
    LOGI("lessonStart", res.dump());
}
void RoomClient::lessonEnd(int timeoutMs)
{
    json paylaod = {};
    json res = requester->request("lesson_end", paylaod, timeoutMs).get();
    LOGI("lessonEnd", res.dump());

}
void RoomClient::logBackup(const json& log, int timeoutMs)
{
    json logfmt = {{"log", log}};
    json res = requester->request("log_backup", logfmt, timeoutMs).get();
    if(res.contains("start_ts"))
    {
        LOGI("log backup", "start_ts: " << res.at("start_ts").dump());
    }
    else
    {
        LOGE("log backup", "start_ts not found");
    }
}
void RoomClient::logComplete(const json& log, int timeoutMs)
{
    LOGI("roomclient", "send logcomplete");
    json j = {{"log", log}};
    LOGI("roomclient", j.dump());
    json res = requester->request("log_complete", j, timeoutMs).get();
}
std::string RoomClient::lessonState(int timeoutMs)
{
    json payload = {};
    std::string ret{"dummy"};
    json res = requester->request("lesson_state", payload, timeoutMs).get();

    if (res.contains("state")) {
        ret = res.at("state").get<std::string>();
        LOGI("lessonState", "state: " << ret);
    } else {
        LOGE("lessonState", "state not found " << res.dump());
    }
    return ret;
}

void RoomClient::attendanceOverride(const std::string& studentId, const std::string& status, const std::string &reason, int timeoutMs)
{
    json j = {
            {"studentId", studentId}, 
            {"status", status},
            {"reason", reason}};
    json res = requester->request("attendance_overrid", j, timeoutMs).get();
}
void RoomClient::attendanceOverride(const std::string& studentId, const std::string& status, int timeoutMs)
{
    json j = {
            {"studentId", studentId}, 
            {"status", status}};
    json res = requester->request("attendance_overrid", j, timeoutMs).get();
}
void RoomClient::getAttendanceResult(json &j)
{
    LOGI("room client", "cb attendance_checked: " << j.dump());
    if (this->callbacks_.onAttendanceChecked) {
        LessonAttendance att = j.get<LessonAttendance>();
        this->callbacks_.onAttendanceChecked(j);
    }
}

// --- Class 관련 ---
void RoomClient::createClass(const std::string& roomId, int timeoutMs) {
    json payload = { {"classId", roomId} };
    requester->request("create_class", payload, timeoutMs).get();
}


void RoomClient::editClass(const std::string& classId, const ClassUpdate& updates, int timeoutMs) {
    json payload = {
        {"classId", classId},
        {"updates", updates}  // NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE 덕분에 자동 직렬화
    };
    requester->request("edit_class", payload, timeoutMs).get();
}


void RoomClient::deleteClass(const std::string& classId, bool hard, int timeoutMs) {
    json payload = { {"classId", classId}, {"hard", hard} };
    requester->request("delete_class", payload, timeoutMs).get();
}

rclass::ClassInfoData RoomClient::classInfo(const std::string& roomName, int timeoutMs) {
    json payload = { {"roomName", roomName} };
    auto res = requester->request("class_info", payload, timeoutMs).get();
    return res.get<ClassInfoData>();
}
std::vector<rclass::ClassData> RoomClient::listClasses(bool includeDead, int timeoutMs) {
    json payload = { {"includeDead", includeDead} };
    auto res = requester->request("list_classes", payload, timeoutMs).get();
    LOGI("listClasses", res.dump());
    return res.get<std::vector<rclass::ClassData>>();
}

// --- LessonTime 관련 ---

rclass::LessonTime RoomClient::addClassTime(const std::string& classId,
                                                const std::string& startWeekday,
                                                const std::string& startTime,
                                                const std::string& endWeekday,
                                                const std::string& endTime,
                                                const std::string& timezone,
                                                int early_open_window,
                                                int timeoutMs) {
    json payload = {
        {"classId", classId},
        {"startWeekday", startWeekday},
        {"startTime", startTime},
        {"endWeekday", endWeekday},
        {"endTime", endTime},
        {"timezone", timezone},
        {"early_open_window", early_open_window}
    };
    auto res = requester->request("add_class_time", payload, timeoutMs).get();
    return res.get<LessonTime>();
}

rclass::LessonTime RoomClient::editClassTime(std::string lesson_time_id,
                                                 const LessonTimeUpdate& updates,
                                                 int timeoutMs) {
    json payload = {
        {"lesson_time_id", lesson_time_id},
        {"updates", updates}
    };
    auto res = requester->request("edit_class_time", payload, timeoutMs).get();
    return res.get<LessonTime>();
}


void RoomClient::deleteClassTime(std::string lesson_time_id, int timeoutMs) {
    json payload = { {"lesson_time_id", lesson_time_id} };
    auto res = requester->request("delete_class_time", payload, timeoutMs).get();
    return;
}

std::vector<rclass::LessonTime> RoomClient::listClassTime(const std::string& classId, int timeoutMs) {
    json payload = { {"classId", classId} };
    auto res = requester->request("list_class_time", payload, timeoutMs).get();
    LOGI("listClassTime", res.get<json>().dump());
    return res.get<std::vector<LessonTime>>();
}

rclass::RoomListResponse
RoomClient::listRoomsByClass(const std::string& classId,
                             int limit,
                             int offset,
                             int timeoutMs)
{
    json payload = {
        {"class_id", classId},
        {"limit", limit},
        {"offset", offset}
    };

    auto res = requester->request("list_rooms_by_class", payload, timeoutMs).get();
    auto jsonRes = res.get<json>();
    
    // result 파싱은 request 내부에서 처리되므로 바로 변환
    return jsonRes.get<RoomListResponse>();
}

json RoomClient::getAttendanceResults(const std::string& roomId, int timeoutMs)
{
    json payload = { {"room_id", roomId} };
    auto res = requester->request("get_attendance_results", payload, timeoutMs).get();

    // 예외 처리: 서버가 올바른 LessonAttendance 구조가 아닌 경우
    if (!res.is_object() || !res.contains("results")) {
        throw std::runtime_error("Invalid attendance result format");
    }

    LOGI("getAttendanceResults", res.dump(2));
    // 🧩 바로 구조체 변환 — 매크로가 자동 변환 수행
    return res;
}


rclass::MyAttendanceResponse
RoomClient::getMyAttendance(
    int limit,
    std::optional<uint64_t> start,
    std::optional<uint64_t> end,
    int timeoutMs
) {
    json payload = { {"limit", limit} };

    if (start.has_value()) payload["start"] = start.value();
    if (end.has_value())   payload["end"] = end.value();

    LOGI("getMyAttendance",
         "Requesting my attendance list (limit=" << limit
         << ", start=" << (start ? std::to_string(*start) : "none")
         << ", end=" << (end ? std::to_string(*end) : "none")
         << ", timeout=" << timeoutMs << ")");

    // 🔹 서버로 요청
    auto res = requester->request("get_my_attendance", payload, timeoutMs).get();

    // 🔹 응답 유효성 검사
    if (!res.is_object() || !res.contains("records")) {
        throw std::runtime_error("Invalid response format from get_my_attendance");
    }

    // 🔹 JSON → 구조체 변환
    auto parsed = res.get<rclass::MyAttendanceResponse>();

    LOGI("getMyAttendance",
         "Received " << parsed.records.size() << " records (total=" << parsed.total_count << ")");

    return parsed;
}
rclass::AttendanceUpdateResult
RoomClient::updateAttendanceResult(const std::string& roomId,
                                   const std::string& attendeeId,
                                   const std::string& status,
                                   const std::string& reason,
                                   bool guest,
                                   int timeoutMs)
{
    nlohmann::json payload = {
        {"room_id", roomId},
        {"attendee_id", attendeeId},
        {"status", status},
        {"reason", reason},
        {"guest", guest}
    };
    auto res = requester->request("update_attendance_result", payload, timeoutMs).get();
    auto jsonRes = res.get<json>();
    LOGI("RoomClient::updateAttendanceResult", jsonRes.dump(2));
    return jsonRes.get<rclass::AttendanceUpdateResult>();
}

json RoomClient::creatAccount(const std::string& id, const std::string&name, const std::string&pwd, int timeoutMs)
{
    json payload = { {"id", id}, {"pwd", pwd}, {"name", name} };
    auto res = requester->request("create_account", payload, timeoutMs).get();

    LOGI("creaetAccount", res.dump(2));
    // 🧩 바로 구조체 변환 — 매크로가 자동 변환 수행
    return res;
}
