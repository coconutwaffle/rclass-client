#pragma once
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <functional>
#include <iostream>
#include <stdexcept>

#include "socket_request.hpp"
#include "log.hpp"
#include <json.hpp>
#include <mediasoupclient.hpp>

#if defined(_MSC_VER)
    #if defined(MYMEDIASOUPAPI_EXPORTS)
        #define MYMEDIASOUPAPI_API __declspec(dllexport)
    #else
        #define MYMEDIASOUPAPI_API __declspec(dllimport)
    #endif
#else
    #define MYMEDIASOUPAPI_API
#endif

class MYMEDIASOUPAPI_API RoomClient {
public:
    using json = nlohmann::json;
    using TransportKind = std::string; // "send" | "recv"
    using GroupsCallback    = std::function<void(const nlohmann::json& groups)>;
    using TransportCallback = std::function<void(const TransportKind& kind, const std::string& state)>;
    using CloseCallback     = std::function<void(sio::client::close_reason const&)>;

    // 외부 콜백들
    GroupsCallback    onGroupsUpdated   = [](const nlohmann::json&) {};
    TransportCallback onTransportState  = [](const TransportKind&, const std::string&) {};

public:
    explicit RoomClient(const std::string& base_url,
                        int connectTimeoutMs = 5000,
                        CloseCallback close_cb = nullptr,
                        GroupsCallback groups_cb = nullptr,
                        TransportCallback transport_cb = nullptr);
    ~RoomClient();

    void join(const std::string& roomId, const std::string& userId, int timeoutMs = 8000);

    std::string startProducing(int track, int timeoutMs = 8000);
    void stopProducing(const std::string& producerId);

    struct ConsumeResult {
        std::string consumerId;
        json placeholderStream;
    };
    ConsumeResult consume(const std::string& producerId, const std::string& kind, int timeoutMs = 8000);
    void closeConsumer(const std::string& id);

    void leave(int timeoutMs = 8000);

    // 채팅
    json chatSend(const std::string& msg, const std::string& mode, const json& send_to, int timeoutMs = 8000);
    json chatHistory(const json& params, int timeoutMs = 8000);

    // 그룹
    int setGroup(int groupId, int videoId, int audioId, int timeoutMs = 8000);
    int delGroup(int groupId, int timeoutMs = 8000);
    json getGroups(int timeoutMs = 8000);
    json getOnlineUsers(int timeoutMs = 8000);

private:
    void createTransports(int timeoutMs);

private:
    std::unique_ptr<SioRequester> requester_;
    std::string sendTransportId_;
    std::string recvTransportId_;
    mediasoupclient::Device device;

    std::unordered_map<std::string, json> producers_;
    std::unordered_map<std::string, json> consumers_;
    std::unordered_set<int> localGroups_;

    uint64_t fake_id_seq_ {0};
};
