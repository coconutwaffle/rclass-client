#pragma once
#include <iostream>
#include <sstream>
#include <fstream>
#include <chrono>
#include <string>
#include <memory>
#include <mutex>
#include <cstdio>
#include <ctime>

#include <windows.h>
#include <io.h>
#include <fcntl.h>

// ──────────────────────────────────────────────
// LoggerFile: LOGI/E/F 등에서만 파일에 기록하는 싱글턴
// ──────────────────────────────────────────────
class LoggerFile {
public:
    static LoggerFile& instance() {
        static LoggerFile inst;
        return inst;
    }

    void open(const std::string& filename) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (ofs_.is_open()) ofs_.close();
        ofs_.open(filename, std::ios::out | std::ios::app);
        if (!ofs_) {
            std::cerr << "[Logger] Failed to open log file: " << filename << std::endl;
        } else {
            std::cout << "[Logger] Logging to " << filename << std::endl;
        }
    }

    void write(const std::string& msg) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (ofs_.is_open()) {
            ofs_ << msg << std::endl;
            ofs_.flush();
        }
    }

private:
    LoggerFile() = default;
    ~LoggerFile() { if (ofs_.is_open()) ofs_.close(); }

    std::ofstream ofs_;
    std::mutex mutex_;
};

// ──────────────────────────────────────────────
// 시간 문자열
// ──────────────────────────────────────────────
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

// ──────────────────────────────────────────────
// printf 스타일 포맷
// ──────────────────────────────────────────────
template<typename ... Args>
std::string string_format(const std::string& format, Args ... args) {
    int size_s = std::snprintf(nullptr, 0, format.c_str(), args...) + 1;
    if (size_s <= 0) throw std::runtime_error("Error during formatting.");
    std::unique_ptr<char[]> buf(new char[size_s]);
    std::snprintf(buf.get(), size_s, format.c_str(), args...);
    return std::string(buf.get(), buf.get() + size_s - 1);
}

// ──────────────────────────────────────────────
// 내부 로깅 함수 (콘솔 + 파일 기록)
// ──────────────────────────────────────────────
inline void _log_write(const std::string& tag, const std::string& msg, bool error = false) {
    std::ostringstream oss;
    oss << "[" << now_str() << "][" << tag << "] " << (error ? "[ERR] " : "") << msg;
    std::string out = oss.str();

    // 콘솔 출력
    if (error)
        std::cerr << out << std::endl;
    else
        std::cout << out << std::endl;

    // 파일 출력 (std::cout / std::cerr 일반출력은 제외)
    LoggerFile::instance().write(out);
}

// ──────────────────────────────────────────────
// 매크로
// ──────────────────────────────────────────────
#define LOGI(tag, msg) \
    do { std::ostringstream oss; oss << msg; _log_write(tag, oss.str(), false); } while (0)

#define LOGE(tag, msg) \
    do { std::ostringstream oss; oss << msg; _log_write(tag, oss.str(), true); } while (0)

#define LOGW(tag, msg) LOGE(tag, msg)

#define LOGF(tag, fmt, ...) \
    do { _log_write(tag, string_format(fmt, __VA_ARGS__), false); } while (0)

#define PRINT_JSON(title, j) \
    LOGI("JSON", std::string(title) + " = " + (j).dump(2))

inline void set_console(){
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    _setmode(_fileno(stdout), _O_TEXT);
    _setmode(_fileno(stderr), _O_TEXT);
}