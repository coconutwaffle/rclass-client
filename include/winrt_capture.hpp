#pragma once

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <export_api.hpp>
#include <d3d11_4.h>
#include <winrt/base.h>

namespace cv {
    class Mat;
}

class WinRTCapture {
public:
    WinRTCapture();
    ~WinRTCapture();

    WinRTCapture(const WinRTCapture&) = delete;
    WinRTCapture& operator=(const WinRTCapture&) = delete;

    WinRTCapture(WinRTCapture&&) noexcept;
    WinRTCapture& operator=(WinRTCapture&&) noexcept;

    bool getWindowList(std::vector<std::wstring>& outList);
    bool selectWindow(int index);
    
    bool getMonitorList(std::vector<std::wstring>& outList);
    bool selectMonitor(int index);

    bool initialize();

    void setOnFrame(std::function<void(const cv::Mat&)> callback);
    void setOnFrame(std::function<void(winrt::com_ptr<ID3D11Texture2D>)> callback);

    void stopAsync();

    void release();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

int run_winrt_capture();