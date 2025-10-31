#include "sio/socket_request.hpp"
#include <sio/json_message.hpp>

#include <sio_client.h>
#include <openssl/ssl.h>
#include <openssl/err.h>

#include <chrono>
#include <thread>
#include <sstream>
#include <stdexcept>
#include <atomic>
#include <mutex>
#include <condition_variable>

#include <log.hpp>

static std::runtime_error make_error(const std::string& context,
                                     const std::string& detail) {
    std::ostringstream oss;
    oss << "[SioRequester] Error in " << context << ": " << detail;
    return std::runtime_error(oss.str());
}

// 전역 SSL 초기화 (프로세스당 1회만)
void InitSSLOnce() {
    static std::once_flag ssl_init_flag;
    std::call_once(ssl_init_flag, []() {
        LOGI("InitSSLOnce", "OpenSSL version: " << OpenSSL_version(OPENSSL_VERSION));
        SSL_library_init();
        SSL_load_error_strings();
        OpenSSL_add_all_algorithms();
    });
}




static CloseReason ToCloseReason(sio::client::close_reason r) {
    switch (r) {
        case sio::client::close_reason_normal: return CloseReason::Normal;
        case sio::client::close_reason_drop: return CloseReason::Drop;
        default: return CloseReason::Unknown;
    }
}

// =========================== Impl 구현 ===========================

class SioRequester::Impl {
public:
    Impl(const std::string& url, int openTimeoutMs, CloseCallback close_cb)
        : connected_(false), failed_(false), close_cb_(std::move(close_cb)) 
    {
        using namespace std::chrono;
        InitSSLOnce();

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
            if (close_cb_) close_cb_(ToCloseReason(reason));
        });
        client_.set_close_listener([this](sio::client::close_reason const& reason) {
            if (close_cb_) close_cb_(ToCloseReason(reason));
        });
        client_.connect(url);

        std::unique_lock<std::mutex> lk(mtx_);
        bool ok = cv_.wait_for(lk, milliseconds(openTimeoutMs), [this] {
            return connected_ || failed_;
        });

        if (!ok) {
            LOGE("SioRequester", "Connection timed out after " << openTimeoutMs << " ms");
            try { client_.sync_close(); } catch (...) {}
            throw make_error("connect", "Socket open timeout");
        }

        if (failed_) {
            LOGE("SioRequester", "Socket open failed");
            try { client_.sync_close(); } catch (...) {}
            throw make_error("connect", "Socket open failed");
        }
    }

    ~Impl() {
        try { client_.sync_close(); } catch (...) {}
    }

    std::future<nlohmann::json> request(
        const std::string& type,
        const nlohmann::json& data,
        int timeoutMs
    ) {
        auto prom = std::make_shared<std::promise<nlohmann::json>>();
        auto fut = prom->get_future();

        sio::socket::ptr sock;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            sock = client_.socket();
            if (!connected_ || !sock) {
                prom->set_exception(std::make_exception_ptr(
                    make_error("request:" + type, "No active socket")));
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
                        if (ack.size() == 0 || !ack[0]) {
                            prom->set_exception(std::make_exception_ptr(
                                make_error("request:" + type, "No ack from server")));
                            return;
                        }

                        nlohmann::json res = from_message(ack[0]);
                        bool ok = false;

                        if (res.contains("result")) {
                            if (res["result"].is_boolean()) ok = res["result"].get<bool>();
                            else if (res["result"].is_number_integer())
                                ok = (res["result"].get<int>() != 0);
                        }

                        if (ok) {
                            prom->set_value(res.value("data", nlohmann::json::object()));
                        } else {
                            std::string msg;
                            if (res.contains("data")) {
                                if (res["data"].is_string())
                                    msg = res["data"].get<std::string>();
                                else
                                    msg = res["data"].dump();
                            } else msg = "Unknown error";
                            prom->set_exception(std::make_exception_ptr(
                                make_error("request:" + type, msg)));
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

    void on(const std::string& event, std::function<void(const nlohmann::json&)> cb) {
        sio::socket::ptr sock;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            sock = client_.socket();
        }
        if (!sock) return;

        sock->on(event, [cb](sio::event& ev) {
            try {
                if (!ev.get_message()) {
                    cb(nlohmann::json::object());
                    return;
                }
                cb(from_message(ev.get_message()));
            } catch (const std::exception& e) {
                LOGE("SioRequester", "Event parse failed: " << e.what());
                cb(nlohmann::json::object());
            }
        });
    }

    bool is_open() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return connected_;
    }

    void close() {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            connected_ = false;
        }
        client_.sync_close();
    }

private:
    sio::client client_;
    mutable std::mutex mtx_;
    std::condition_variable cv_;
    bool connected_;
    bool failed_;
    CloseCallback close_cb_;
};

// =========================== 외부 래퍼 ===========================

SioRequester::SioRequester(const std::string& url, int openTimeoutMs, CloseCallback close_cb)
    : impl_(std::make_unique<Impl>(url, openTimeoutMs, std::move(close_cb))) {}

SioRequester::~SioRequester() = default;

std::future<nlohmann::json> SioRequester::request(
    const std::string& type, const nlohmann::json& data, int timeoutMs) {
    return impl_->request(type, data, timeoutMs);
}

void SioRequester::on(const std::string& event, std::function<void(const nlohmann::json&)> cb) {
    impl_->on(event, std::move(cb));
}

bool SioRequester::is_open() const {
    return impl_->is_open();
}

void SioRequester::close() {
    impl_->close();
}
