// Logger.hpp
#pragma once
#include <string>
#include <iostream>
#include <chrono>
#include <ctime>
#include <json.hpp>

// --- 간단한 타임스탬프 로그 헬퍼 ---
inline std::string now_str() {
    using namespace std::chrono;
    auto tp = system_clock::now();
    std::time_t t = system_clock::to_time_t(tp);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return std::string(buf);
}

// --- 매크로 ---
#define LOGI(tag, msg) std::cout << "[" << now_str() << "][" << tag << "] " << msg << std::endl
#define LOGE(tag, msg) std::cerr << "[" << now_str() << "][" << tag << "][ERR] " << msg << std::endl

using json = nlohmann::json;
void print_json(const std::string& title, const json& j) {
    LOGI("JSON", title + " = " + j.dump(2));
}