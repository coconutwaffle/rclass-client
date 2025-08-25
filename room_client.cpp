#include "room_client.hpp"
#include "log.hpp"
#include "Transport.hpp"
#include "Producer.hpp"
#include "Consumer.hpp"
#include <future>
#include <sstream>
#include <atomic>

/******************************************************************************
 Mediasoup Transport Listeners
******************************************************************************/

std::atomic<bool> need_init{true};

std::future<void> RoomClient::OnConnect(mediasoupclient::Transport* transport, const nlohmann::json& dtlsParameters) {
    LOGI("RoomClient", "OnConnect(transportId: " << transport->GetId() << ")");
    
    std::promise<void> promise;
    try {
        requester->request("connect_transport", {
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

void RoomClient::OnConnectionStateChange(mediasoupclient::Transport* transport, const std::string& connectionState) {
    std::stringstream ss;
    ss << "OnConnectionStateChange(transportId: " << transport->GetId() << ", state: " << connectionState << ")";
    LOGI("RoomClient", ss.str());

    if (transport == sendTransport.get()) {
        onTransportState("send", connectionState);
    } else if (transport == recvTransport.get()) {
        onTransportState("recv", connectionState);
    }
}

std::future<std::string> RoomClient::OnProduce(mediasoupclient::SendTransport* transport, const std::string& kind, nlohmann::json rtpParameters, const nlohmann::json& appData) {
    std::stringstream ss;
    ss << "OnProduce(transportId: " << transport->GetId() << ", kind: " << kind << ")";
    LOGI("RoomClient", ss.str());
    
    std::promise<std::string> promise;
    try {
        json resp = requester->request("produce", {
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

std::future<std::string> RoomClient::OnProduceData(mediasoupclient::SendTransport* transport, const nlohmann::json& sctpStreamParameters, const std::string& label, const std::string& protocol, const nlohmann::json& appData) {
    LOGI("RoomClient", "OnProduceData(transportId: " << transport->GetId() << ")");
    
    std::promise<std::string> promise;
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

void RoomClient::OnTransportClose(mediasoupclient::Producer* producer) {
    LOGI("RoomClient", "Producer's transport closed (producerId: " << producer->GetId() << ")");
    producers.erase(producer->GetId());
}

void RoomClient::OnTransportClose(mediasoupclient::Consumer* consumer) {
    LOGI("RoomClient", "Consumer's transport closed (consumerId: " << consumer->GetId() << ")");
    consumers.erase(consumer->GetId());
}


/******************************************************************************
 RoomClient
******************************************************************************/

RoomClient::RoomClient(const std::string& base_url,
                       int connectTimeoutMs,
                       CloseCallback close_cb,
                       GroupsCallback groups_cb,
                       TransportCallback transport_cb)
{
    if (groups_cb)    onGroupsUpdated  = std::move(groups_cb);
    if (transport_cb) onTransportState = std::move(transport_cb);
    bool expected = true;
    if(need_init.compare_exchange_strong(expected, false))
    {
        mediasoupclient::Initialize();
    }
    requester = std::make_unique<SioRequester>(base_url, connectTimeoutMs,
        [this, close_cb](sio::client::close_reason const& reason) {
            try {
                if (close_cb) close_cb(reason);
            } catch (...) {}
        });

    requester->on("update_groups",
        [this](const json& j) {
            try { onGroupsUpdated(j); }
            catch (...) {}
        });
}

RoomClient::~RoomClient() {
    try { leave(); } catch (...) {}
    bool expected = false;
    if(need_init.compare_exchange_strong(expected, true))
    {
        mediasoupclient::Cleanup();
    }
}

void RoomClient::join(const std::string& roomId, const std::string& userId, int timeoutMs) {
    if (roomId.empty() || userId.empty())
        throw std::invalid_argument("Room ID and User ID are required");

    json j = { {"roomId", roomId}, {"clientId", userId} };
    json joinResp = requester->request("join_room", j, timeoutMs).get();

    if (!joinResp.contains("rtpCapabilities"))
        throw std::runtime_error("join_room response missing 'rtpCapabilities'");

    json rtpCapabilities = joinResp["rtpCapabilities"];
    device = std::make_unique<mediasoupclient::Device>();
    device->Load(rtpCapabilities);

    requester->request("store_rtp_capabilities",
        json{{"rtpCapabilities", device->GetRtpCapabilities()}}, timeoutMs).get();


    createTransports(timeoutMs);

    json groups = getGroups(timeoutMs);
    onGroupsUpdated(groups);
}

std::string RoomClient::startProducing(int track, int timeoutMs) {
    if (!sendTransport) throw std::runtime_error("Send transport not initialized");
    
    json appData = { {"trackId", track} };
    auto producer = sendTransport->Produce(this, nullptr, nullptr, nullptr, &appData);
    if (!producer) {
        LOGE("RoomClient", "Failed to create producer");
        return "";
    }

    producers[producer->GetId()] = std::unique_ptr<mediasoupclient::Producer>(producer);
    return producer->GetId();
}

void RoomClient::stopProducing(const std::string& producerId) {
    auto it = producers.find(producerId);
    if (it != producers.end()) {
        it->second->Close();
        producers.erase(it);
    }
}

RoomClient::ConsumeResult RoomClient::consume(const std::string& producerId,
                                              const std::string& kind, int timeoutMs) {
    if (!recvTransport) throw std::runtime_error("Recv transport not initialized");

    json params = {
        {"producerId", producerId},
        {"rtpCapabilities", device->GetRtpCapabilities()}
    };
    json resp = requester->request("consume", params, timeoutMs).get();

    json rtpParameters = resp.at("rtpParameters");
    auto consumer = recvTransport->Consume(this, 
        resp.at("id"), 
        resp.at("producerId"), 
        resp.at("kind"), 
        &rtpParameters
    );

    if (!consumer) {
        throw std::runtime_error("Failed to create consumer");
    }

    consumers[consumer->GetId()] = std::unique_ptr<mediasoupclient::Consumer>(consumer);
    requester->request("resume_consumer", json{{"consumerId", consumer->GetId()}}, timeoutMs).get();

    return ConsumeResult{ consumer->GetId(), json{{"note", "TODO: MediaStream placeholder"}} };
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
    consumers.clear();
    sendTransport.reset();
    recvTransport.reset();
    device.reset();
	mediasoupclient::Cleanup();

    if (requester) requester->close();
}

RoomClient::json RoomClient::chatSend(const std::string& msg, const std::string& mode,
                                      const json& send_to, int timeoutMs) {
    json payload = { {"msg", msg}, {"mode", mode}, {"send_to", send_to} };
    return requester->request("chat_send", payload, timeoutMs).get();
}

RoomClient::json RoomClient::chatHistory(const json& params, int timeoutMs) {
    return requester->request("chat_history", params, timeoutMs).get();
}

int RoomClient::setGroup(int groupId, int videoId, int audioId, int timeoutMs) {
    json data = requester->request("set_group",
        json{{"groupId", groupId}, {"video_id", videoId}, {"audio_id", audioId}}, timeoutMs).get();
    int newId = data.value("groupId", -1);
    if (newId >= 0) localGroups.insert(newId);
    return newId;
}

int RoomClient::delGroup(int groupId, int timeoutMs) {
    json data = requester->request("del_group", json{{"groupId", groupId}}, timeoutMs).get();
    localGroups.erase(groupId);
    return data.value("deletedGroupId", -1);
}

RoomClient::json RoomClient::getGroups(int timeoutMs) {
    return requester->request("get_groups", json::object(), timeoutMs).get();
}

RoomClient::json RoomClient::getOnlineUsers(int timeoutMs) {
    return requester->request("get_online_users", json::object(), timeoutMs).get();
}

void RoomClient::createTransports(int timeoutMs) {
    if (!device) throw std::runtime_error("Device not loaded");
    // Create send transport
    {
        json params = requester->request("create_transport", {{"producing", true}, {"consuming", false}}, timeoutMs).get();
        sendTransport = std::unique_ptr<mediasoupclient::SendTransport>(
            device->CreateSendTransport(this,
                params.at("id"),
                params.at("iceParameters"),
                params.at("iceCandidates"),
                params.at("dtlsParameters"),
                params.at("sctpParameters")
            )
        );
    }

    // Create recv transport
    {
        json params = requester->request("create_transport", {{"producing", false}, {"consuming", true}}, timeoutMs).get();
        recvTransport = std::unique_ptr<mediasoupclient::RecvTransport>(
            device->CreateRecvTransport(this,
                params.at("id"),
                params.at("iceParameters"),
                params.at("iceCandidates"),
                params.at("dtlsParameters"),
                params.at("sctpParameters")
            )
        );
    }
}
