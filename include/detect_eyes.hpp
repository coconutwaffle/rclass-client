// detect_eyes.hpp
#pragma once

#include <string>
#include <cstdint>
#include <json.hpp>

// nlohmann::json alias
using json = nlohmann::json;

// 콜백 함수 포인터 시그니처
// (캡처 없는 람다는 자동 변환되어 할당 가능)
using EyeEventCallback = void (*)(const json&);

// 런타임 설정
struct Settings {
    double block_seconds = 2.0;            // N (블록 길이)
    double block_open_threshold = 0.80;    // 블록을 OPEN으로 보려면 이 비율 이상 open
    double alert_after_drowsy_s = 3.0;     // M_drowsy (양눈 감김 연속 → 경보)
    double alert_after_noface_s = 3.0;     // M_noface (얼굴 없음 연속 → 경보)
    double recover_after_drowsy_s = 2.0;   // K_drowsy (눈뜸 연속 → 졸음 복귀)
    double recover_after_noface_s = 1.0;   // K_noface (얼굴 보임 연속 → 이탈 복귀)
    std::string pipe_name = R"(\\.\pipe\blinkpipe)";

    // 이벤트 콜백(단일) — nullptr이면 콜백 호출 안 함
    EyeEventCallback callback = nullptr;
    bool realtime_log = true;
};

// 메인 실행 (설정 직접 주입)
json detect_eyes(const Settings& cfg);

// argv 파서 포함 진입점(예: main에서 호출)
int run_test_from_argv(int argc, char** argv);

void print_result(const json& result);