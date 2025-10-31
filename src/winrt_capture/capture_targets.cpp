#include "winrt_capture/capture_targets.hpp"
#include <iostream>
#include <shared_mutex>   // ✅ Reader-Writer lock
#include <mutex>

namespace CaptureTargets {

static std::vector<WindowInfo> g_windows;
static std::vector<MonitorInfo> g_monitors;

// ✅ 읽기/쓰기 락 분리
static std::shared_mutex g_windowMutex;
static std::shared_mutex g_monitorMutex;

// ---------------------- //
//   Window 관련 함수
// ---------------------- //
const std::vector<WindowInfo>& listWindows() {
    std::vector<WindowInfo> tmp;

    EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        if (!IsWindowVisible(hwnd)) return TRUE;

        DWORD pid;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == GetCurrentProcessId()) return TRUE;
        if (IsHungAppWindow(hwnd)) return TRUE; // 응답 없는 창 skip

        int textLen = GetWindowTextLengthW(hwnd);
        if (textLen <= 0) return TRUE; // 타이틀 없는 창 skip

        wchar_t title[256];
        GetWindowTextW(hwnd, title, 256);

        reinterpret_cast<std::vector<WindowInfo>*>(lParam)
            ->push_back({ hwnd, title });
        return TRUE;
    }, reinterpret_cast<LPARAM>(&tmp));
    {
        std::unique_lock lock(g_windowMutex);
        g_windows.clear();
        g_windows = std::move(tmp);
    }
    return g_windows;
}

HWND selectWindow(int index) {
    // 읽기 전용 접근
    std::shared_lock lock(g_windowMutex);
    if (index < 0 || index >= static_cast<int>(g_windows.size()))
        return nullptr;
    return g_windows[index].handle;
}

// ---------------------- //
//   Monitor 관련 함수
// ---------------------- //
const std::vector<MonitorInfo>& listMonitors() {
    std::unique_lock lock(g_monitorMutex);
    g_monitors.clear();

    EnumDisplayMonitors(nullptr, nullptr,
        [](HMONITOR hMon, HDC, LPRECT, LPARAM p) -> BOOL {
            MONITORINFOEXW mi{ sizeof(mi) };
            if (GetMonitorInfoW(hMon, &mi))
                reinterpret_cast<std::vector<MonitorInfo>*>(p)
                    ->push_back({ hMon, mi.szDevice });
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&g_monitors)
    );

    return g_monitors;
}

HMONITOR selectMonitor(int index) {
    std::shared_lock lock(g_monitorMutex);
    if (index < 0 || index >= static_cast<int>(g_monitors.size()))
        return nullptr;
    return g_monitors[index].handle;
}

} // namespace CaptureTargets
