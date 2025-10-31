#pragma once
#include <vector>
#include <string>
#include <windows.h>

namespace CaptureTargets {

    // 창 정보 구조체
    struct WindowInfo {
        HWND handle;
        std::wstring title;
    };

    // 모니터 정보 구조체
    struct MonitorInfo {
        HMONITOR handle;
        std::wstring name;
    };

    // 항상 최신 목록을 반환 (호출 시마다 새로 갱신)
    const std::vector<WindowInfo>& listWindows();
    const std::vector<MonitorInfo>& listMonitors();

    // 가장 최근의 목록을 기준으로 인덱스 선택
    HWND selectWindow(int index);
    HMONITOR selectMonitor(int index);
}
