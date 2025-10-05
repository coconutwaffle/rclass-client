#pragma once

#include <string>
#include <vector>
#include <memory>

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
    bool initialize();
    bool captureFrame(cv::Mat& frame);
    void release();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

extern "C" __declspec(dllexport) int run_winrt_capture();
