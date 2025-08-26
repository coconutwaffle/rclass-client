//socket_test
#pragma once
#include <sio_client.h>
#include <future>
#include <atomic>
#include <thread>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <stdexcept>
#include <iostream>
#include "json_message.hpp" // to_message / from_message
#include "log.hpp"
#include "socket_request.hpp"


int main() {
    auto onClose = [](sio::client::close_reason reason) {
        std::cout << "[INFO] socket closed. reason = " << reason << std::endl;
        // reason 값은 enum, 예: close_reason_normal, close_reason_drop 등
    };

    try {
        SioRequester sio("https://test.coconutwaffle.org:7000", 5000, onClose);

        sio.on("update_groups", [](const nlohmann::json& j){
            std::cout << "[update_groups] " << j.dump() << std::endl;
        });

        nlohmann::json payload = { {"roomId","asdf"}, {"clientId","zxcv"} };
        auto fut = sio.request("join_room", payload);
        std::cout << "server data: " << fut.get().dump() << std::endl;

        std::cout << "Press Enter to exit.\n";
        std::cin.get();

        sio.close(); // 여기서도 close_cb가 실행됨
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << std::endl;
    }
}