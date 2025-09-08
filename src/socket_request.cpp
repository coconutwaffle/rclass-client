// socket_request.cpp
#include <socket_request.hpp>
#include <json_message.hpp>

#include <chrono>
#include <thread>
#include <stdexcept>
#include <log.hpp>

static std::runtime_error make_error(const std::string& context,
                                     const std::string& detail) {
    std::ostringstream oss;
    oss << "[SioRequester] Error in " << context << ": " << detail;
    return std::runtime_error(oss.str());
}

SioRequester::SioRequester(const std::string& url,
                           int openTimeoutMs,
                           CloseCallback close_cb)
    : connected_(false), failed_(false), close_cb_(std::move(close_cb))
{
    using namespace std::chrono;

    client_.set_open_listener([this]() {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            connected_ = true;
        }
        cv_.notify_all();
    });

    client_.set_fail_listener([this]() {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            failed_ = true;
        }
        cv_.notify_all();
    });

    client_.set_close_listener([this](sio::client::close_reason const& reason) {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            connected_ = false;
        }
        cv_.notify_all();
        if (close_cb_) close_cb_(reason);
    });

    client_.connect(url);

    std::unique_lock<std::mutex> lk(mtx_);
    bool ok = cv_.wait_for(lk, milliseconds(openTimeoutMs), [this] {
        return connected_ || failed_;
    });

    if (!ok) {
        LOGE("SioRequester", "Connection timed out after " << openTimeoutMs << " ms" );
        try { client_.sync_close(); } catch (...) {}
        throw make_error("connect", "Socket open timeout");
    }

    if (failed_) {
        LOGE("SioRequester", "Socket open failed");
        try { client_.sync_close(); } catch (...) {}
        throw make_error("connect", "Socket open failed");
    }
}

SioRequester::~SioRequester() {
    try {
        client_.sync_close(); // 사용 중인 버전에 따라 close()만 있는 경우 close() 호출
    } catch (...) {}
}

std::future<nlohmann::json> SioRequester::request(
    const std::string& type,
    const nlohmann::json& data,
    int timeoutMs
) {
    auto prom = std::make_shared<std::promise<nlohmann::json>>();
    auto fut  = prom->get_future();
    sio::socket::ptr sock;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        sock = client_.socket();
        if (!connected_ || !sock) {
            LOGE("SioRequester", "request(" << type << ") failed: no active socket");
            prom->set_exception(std::make_exception_ptr(
                make_error("request:" + type, "No socket connection")));
            return fut;
        }
    }

    auto settled = std::make_shared<std::atomic_bool>(false);

    std::thread([prom, settled, type, timeoutMs]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(timeoutMs));
        if (!settled->exchange(true)) {
            prom->set_exception(std::make_exception_ptr(
                make_error("request:" + type, "Request timeout")));
        }
    }).detach();

    try {
        sock->emit(type, to_message(data),
            [prom, settled, type](sio::message::list const& ack) {
                if (settled->exchange(true)) return;

                try { 
                    if (ack.size() == 0) {
                        prom->set_exception(std::make_exception_ptr(
                            make_error("request:" + type, "Server no ack")));
                        return;
                    }
                    nlohmann::json res = from_message(ack[0]);

                    bool ok = false;
                    if (res.contains("result")) {
                        if (res["result"].is_boolean()) ok = res["result"].get<bool>();
                        else if (res["result"].is_number_integer()) ok = (res["result"].get<int>() != 0);
                    }

                    if (ok) {
                        prom->set_value(res.value("data", nlohmann::json::object()));
                    } else {
                        std::string msg;
                        if (res.contains("data")) {
                            if (res["data"].is_string()) msg = res["data"].get<std::string>();
                            else                          msg = res["data"].dump();
                        } else msg = "Unknown error";
                        prom->set_exception(std::make_exception_ptr(make_error("request:" + type, msg)));
                    }
                } catch (const std::exception& e) {
                    prom->set_exception(std::make_exception_ptr(
                        make_error("request:" + type, e.what())));
                }
            }
        );
    } catch (const std::exception& e) {
        if (!settled->exchange(true)) {
            prom->set_exception(std::make_exception_ptr(
                make_error("request:" + type, e.what())));
        }
    }

    return fut;
}

void SioRequester::on(const std::string& event, std::function<void(const nlohmann::json&)> cb) {
    if (!client_.socket()) return;
    client_.socket()->on(event, [cb](sio::event& ev) {
        try {
            if(!ev.get_message()) {
                LOGE("SioRequester", "received null payload");
                cb(nlohmann::json::object());
            } else
            {
                nlohmann::json j = from_message(ev.get_message());
                cb(j);
            }
        } catch (const std::exception& e) {
            LOGE("SioRequester", "Failed to parse event: " << e.what());
            cb(nlohmann::json::object());
        }
    });
}

bool SioRequester::is_open() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return connected_;
}

void SioRequester::close() {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        connected_ = false;
    }
    client_.sync_close();
}
