//socket_test
#include <iostream>
#include <exception>   // std::exception
#include <json.hpp>
#include <log.hpp>
#include <sio/socket_request.hpp>

int socket_test() {
    auto onClose = [](CloseReason reason) {
        std::cout << "[INFO] socket closed. reason = ";
        switch (reason) {
            case CloseReason::Normal:    std::cout << "Normal"; break;
            case CloseReason::Drop:      std::cout << "Drop"; break;
            case CloseReason::Unknown:   std::cout << "Unknown"; break;
        }
        std::cout << std::endl;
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