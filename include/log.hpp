// Logger.hpp
#pragma once
#include <iostream>
#include <sstream>
#include <chrono>
#include <iomanip>
#include <string>
#include <vector>
#include <memory>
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

// --- printf 스타일 포맷팅 함수 ---
template<typename ... Args>
std::string string_format( const std::string& format, Args ... args )
{
    int size_s = std::snprintf( nullptr, 0, format.c_str(), args ... ) + 1; // Extra space for '\0'
    if( size_s <= 0 ){ throw std::runtime_error( "Error during formatting." ); }
    auto size = static_cast<size_t>( size_s );
    std::unique_ptr<char[]> buf( new char[ size ] );
    std::snprintf( buf.get(), size, format.c_str(), args ... );
    return std::string( buf.get(), buf.get() + size - 1 ); // We don't want the '\0' inside
}


// --- 매크로 ---
#define LOGI(tag, msg) \
  do { \
    std::ostringstream oss; \
    oss << msg; \
    std::cout << "[" << now_str() << "][" << tag << "] " << oss.str() << std::endl; \
  } while (0)

#define LOGE(tag, msg) \
  do { \
    std::ostringstream oss; \
    oss << msg; \
    std::cerr << "[" << now_str() << "][" << tag << "][ERR] " << oss.str() << std::endl; \
  } while (0)

// --- 포맷팅 지원 매크로 ---
#define LOGF(tag, fmt, ...) \
  do { \
    std::cout << "[" << now_str() << "][" << tag << "] " << string_format(fmt, __VA_ARGS__) << std::endl; \
  } while (0)


#define PRINT_JSON(title, j) \
    LOGI("JSON", std::string(title) + " = " + (j).dump(2))
