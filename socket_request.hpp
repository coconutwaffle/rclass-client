//socket_request.hpp
#pragma once
#include <sio_client.h>
#include <json.hpp>
#include <future>
#include <thread>
#include <atomic>
#include <stdexcept>
#include "json_message.hpp"

#if defined(_MSC_VER)
    #if defined(REQUESTER_EXPORTS)
        #define REQUESTER_API __declspec(dllexport)
    #else
        #define REQUESTER_API __declspec(dllimport)
    #endif
#else
    #define REQUESTER_API
#endif

/// @class SioRequester
/// @brief socket.io-client-cpp를 감싸서 요청/응답, 이벤트 등록, 재연결을 쉽게 지원하는 유틸 클래스
class REQUESTER_API SioRequester {
public:
    using CloseCallback = std::function<void(sio::client::close_reason)>;

    explicit SioRequester(const std::string& url,
                          int openTimeoutMs = 5000,
                          CloseCallback close_cb = nullptr);

    ~SioRequester();

    // JS: request(type, data, timeoutMs)와 동일한 의미
    // 서버 응답 스키마: { "result": bool, "data": any } 를 가정
    std::future<nlohmann::json> request(
        const std::string& type,
        const nlohmann::json& data = nlohmann::json::object(),
        int timeoutMs = 8000
    );

    // 선택: 서버에서 푸시 이벤트를 받으려면 등록용 helper
    void on(const std::string& event, std::function<void(const nlohmann::json&)> cb);

    bool is_open() const;

    void close();

private:
    sio::client client_;
    mutable std::mutex mtx_;
    std::condition_variable cv_;
    std::atomic_bool connected_;
    CloseCallback close_cb_;
};
