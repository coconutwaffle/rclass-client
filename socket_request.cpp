//socket_request.cpp
#include "socket_request.hpp"
#include "json_message.hpp"

#include <chrono>
#include <thread>
#include <stdexcept>

SioRequester::SioRequester(const std::string& url,
                           int openTimeoutMs,
                           CloseCallback close_cb)
    : connected_(false), close_cb_(std::move(close_cb))
{
    using namespace std::chrono;

    client_.set_open_listener([this]() {
        connected_.store(true);
        cv_.notify_all();
    });
    client_.set_fail_listener([this]() {
        connected_.store(false);
        cv_.notify_all();
    });
    client_.set_close_listener([this](sio::client::close_reason const& reason) {
        connected_.store(false);
        cv_.notify_all();
        if (close_cb_) {
            close_cb_(reason);  // 닫힘 이유 전달
        }
    });
    
    client_.connect(url);

    std::unique_lock<std::mutex> lk(mtx_);
    if (!cv_.wait_for(lk, milliseconds(openTimeoutMs), [this]{ return connected_.load(); })) {
        try { client_.close(); } catch (...) {}
        throw std::runtime_error("Socket open timeout");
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

    if (!connected_.load() || !client_.socket()) {
        prom->set_exception(std::make_exception_ptr(std::runtime_error("No socket connection")));
        return fut;
    }

    auto settled = std::make_shared<std::atomic_bool>(false);
    settled->store(false);

    auto timer = std::make_shared<std::thread>([prom, settled, type, timeoutMs]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(timeoutMs));
        if (!settled->load()) {
            settled->store(true);
            prom->set_exception(std::make_exception_ptr(
                std::runtime_error(std::string("Request timeout: ") + type)));
        }
    });
    timer->detach();

    try {
        client_.socket()->emit(type, to_message(data),
            [prom, settled, type](sio::message::list const& ack) {
                if (settled->load()) return;
                settled->store(true);

                try {
                    if (ack.size() == 0) {
                        prom->set_exception(std::make_exception_ptr(
                            std::runtime_error(std::string("Server no ack: ") + type)));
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
                        std::string msg = "Request failed: " + type;
                        if (res.contains("data")) {
                            if (res["data"].is_string()) msg = res["data"].get<std::string>();
                            else                          msg = res["data"].dump();
                        }
                        prom->set_exception(std::make_exception_ptr(std::runtime_error(msg)));
                    }
                } catch (const std::exception& e) {
                    prom->set_exception(std::make_exception_ptr(e));
                }
            }
        );
    } catch (const std::exception& e) {
        if (!settled->load()) {
            settled->store(true);
            prom->set_exception(std::make_exception_ptr(e));
        }
    }

    return fut;
}

void SioRequester::on(const std::string& event, std::function<void(const nlohmann::json&)> cb) {
    if (!client_.socket()) return;
    client_.socket()->on(event, [cb](sio::event& ev) {
        try {
            nlohmann::json j = from_message(ev.get_message());
            cb(j);
        } catch (...) {
            cb(nlohmann::json::object());
        }
    });
}

bool SioRequester::is_open() const {
    return connected_.load();
}

void SioRequester::close() {
    connected_.store(false);
    client_.sync_close();
}
