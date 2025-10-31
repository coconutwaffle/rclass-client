#pragma once

#include <json.hpp>
#include <string>
#include <functional>
#include <future>
#include <memory>

#include <export_api.hpp>
enum class CloseReason {
    Normal,
    Drop,
    Unknown
};

/// @class SioRequester
/// @brief socket.io-client-cpp를 감싸서 요청/응답, 이벤트 등록, 재연결을 쉽게 지원하는 유틸 클래스
class EXPORT_API SioRequester {
public:
    using CloseCallback = std::function<void(CloseReason)>;

    explicit SioRequester(const std::string& url,
                          int openTimeoutMs = 5000,
                          CloseCallback close_cb = nullptr);
    ~SioRequester();

    std::future<nlohmann::json> request(
        const std::string& type,
        const nlohmann::json& data = nlohmann::json::object(),
        int timeoutMs = 8000
    );

    void on(const std::string& event, std::function<void(const nlohmann::json&)> cb);

    bool is_open() const;
    void close();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
