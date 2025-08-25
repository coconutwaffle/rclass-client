#include "room_client.hpp"

RoomClient::RoomClient(const std::string& base_url,
                       int connectTimeoutMs,
                       CloseCallback close_cb,
                       GroupsCallback groups_cb,
                       TransportCallback transport_cb)
{
    if (groups_cb)    onGroupsUpdated  = std::move(groups_cb);
    if (transport_cb) onTransportState = std::move(transport_cb);

    requester_ = std::make_unique<SioRequester>(base_url, connectTimeoutMs,
        [this, close_cb](sio::client::close_reason const& reason) {
            try {
                if (close_cb) close_cb(reason);
            } catch (...) {}
        });

    requester_->on("update_groups",
        [this](const json& j) {
            try { onGroupsUpdated(j); }
            catch (...) {}
        });
}

RoomClient::~RoomClient() {
    try { leave(); } catch (...) {}
}

void RoomClient::join(const std::string& roomId, const std::string& userId, int timeoutMs) {
    if (roomId.empty() || userId.empty())
        throw std::invalid_argument("Room ID and User ID are required");

    json j = { {"roomId", roomId}, {"clientId", userId} };
    json joinResp = requester_->request("join_room", j, timeoutMs).get();

    if (!joinResp.contains("rtpCapabilities"))
        throw std::runtime_error("join_room response missing 'rtpCapabilities'");

    json rtpCapabilities = joinResp["rtpCapabilities"];
    device = mediasoupclient::Device();
    device.Load(rtpCapabilities);

    requester_->request("store_rtp_capabilities",
        json{{"rtpCapabilities", rtpCapabilities}}, timeoutMs).get();

    createTransports(timeoutMs);

    json groups = getGroups(timeoutMs);
    onGroupsUpdated(groups);
}

std::string RoomClient::startProducing(int track, int timeoutMs) {
    (void)track; (void)timeoutMs;
    std::string fakeId = "producer_" + std::to_string(++fake_id_seq_);
    producers_.emplace(fakeId, json{});
    return fakeId;
}

void RoomClient::stopProducing(const std::string& producerId) {
    auto it = producers_.find(producerId);
    if (it != producers_.end()) producers_.erase(it);
}

RoomClient::ConsumeResult RoomClient::consume(const std::string& producerId,
                                              const std::string& kind, int timeoutMs) {
    (void)kind;
    json resp = requester_->request("consume",
        json{{"producerId", producerId}, {"transportId", recvTransportId_}}, timeoutMs).get();

    std::string id = resp.value("id", "");
    json rtpParameters = resp.value("rtpParameters", json::object());
    if (id.empty()) id = "consumer_" + std::to_string(++fake_id_seq_);

    consumers_.emplace(id, json{{"producerId", producerId}, {"rtpParameters", rtpParameters}});
    requester_->request("resume_consumer", json{{"consumerId", id}}, timeoutMs).get();

    return ConsumeResult{ id, json{{"note", "TODO: MediaStream placeholder"}} };
}

void RoomClient::closeConsumer(const std::string& id) {
    auto it = consumers_.find(id);
    if (it != consumers_.end()) consumers_.erase(it);
}

void RoomClient::leave(int timeoutMs) {
    for (auto it = localGroups_.begin(); it != localGroups_.end();) {
        int gid = *it;
        try { delGroup(gid, timeoutMs); } catch (...) {}
        it = localGroups_.erase(it);
    }
    producers_.clear();
    consumers_.clear();
    sendTransportId_.clear();
    recvTransportId_.clear();

    if (requester_) requester_->close();
}

RoomClient::json RoomClient::chatSend(const std::string& msg, const std::string& mode,
                                      const json& send_to, int timeoutMs) {
    json payload = { {"msg", msg}, {"mode", mode}, {"send_to", send_to} };
    return requester_->request("chat_send", payload, timeoutMs).get();
}

RoomClient::json RoomClient::chatHistory(const json& params, int timeoutMs) {
    return requester_->request("chat_history", params, timeoutMs).get();
}

int RoomClient::setGroup(int groupId, int videoId, int audioId, int timeoutMs) {
    json data = requester_->request("set_group",
        json{{"groupId", groupId}, {"video_id", videoId}, {"audio_id", audioId}}, timeoutMs).get();
    int newId = data.value("groupId", -1);
    if (newId >= 0) localGroups_.insert(newId);
    return newId;
}

int RoomClient::delGroup(int groupId, int timeoutMs) {
    json data = requester_->request("del_group", json{{"groupId", groupId}}, timeoutMs).get();
    localGroups_.erase(groupId);
    return data.value("deletedGroupId", -1);
}

RoomClient::json RoomClient::getGroups(int timeoutMs) {
    return requester_->request("get_groups", json::object(), timeoutMs).get();
}

RoomClient::json RoomClient::getOnlineUsers(int timeoutMs) {
    return requester_->request("get_online_users", json::object(), timeoutMs).get();
}

void RoomClient::createTransports(int timeoutMs) {
    {
        json sendParams = requester_->request("create_transport", json::object(), timeoutMs).get();
        sendTransportId_ = sendParams.value("id", "sendTransport");
        onTransportState("send", "connecting");
        onTransportState("send", "connected");
    }
    {
        json recvParams = requester_->request("create_transport", json::object(), timeoutMs).get();
        recvTransportId_ = recvParams.value("id", "recvTransport");
        onTransportState("recv", "connecting");
        onTransportState("recv", "connected");
    }
}
