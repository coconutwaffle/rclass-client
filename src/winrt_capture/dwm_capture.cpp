// win_capture.cpp
#include <windows.h>
#include <string>
#include <iostream>
#include <vector>
#include <opencv2/opencv.hpp>
#include <io.h>
#include <fcntl.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// Helper to convert wstring to UTF-8 string for cout
std::string WStringToString(const std::wstring& wstr) {
    if (wstr.empty()) return std::string();
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
    return strTo;
}

struct WindowInfo {
    HWND hwnd;
    std::wstring title;
};

class WindowCapture {
public:
    WindowCapture() : hwnd_(nullptr), hdcWindow_(nullptr), hdcMem_(nullptr),
                      hDIB_(nullptr), bits_(nullptr), width_(0), height_(0) {}
    ~WindowCapture() { release(); }

    static std::vector<WindowInfo> get_list();
    bool select_window(int index, const std::vector<WindowInfo>& list);

    bool initialize();
    bool captureFrame(cv::Mat& frame);
    void release();

private:
    HWND hwnd_;
    HDC hdcWindow_;
    HDC hdcMem_;
    HBITMAP hDIB_;
    void* bits_;
    int width_;
    int height_;
    BITMAPINFO bmi_{};

    bool createDIB(int w, int h);
    bool checkResize();
};

std::vector<WindowInfo> WindowCapture::get_list() {
    std::vector<WindowInfo> list;
    EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        wchar_t title[256];
        GetWindowTextW(hwnd, title, 256);
        if (IsWindowVisible(hwnd) && wcslen(title) > 0) {
            auto& v = *reinterpret_cast<std::vector<WindowInfo>*>(lParam);
            v.push_back({ hwnd, title });
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&list));
    return list;
}

bool WindowCapture::select_window(int index, const std::vector<WindowInfo>& list) {
    if (index < 0 || index >= (int)list.size()) {
        std::cerr << "Invalid index." << std::endl;
        return false;
    }
    hwnd_ = list[index].hwnd;
    return true;
}

bool WindowCapture::initialize() {
    if (!hwnd_) return false;

    RECT rc;
    GetClientRect(hwnd_, &rc);
    width_ = rc.right - rc.left;
    height_ = rc.bottom - rc.top;

    hdcWindow_ = GetDC(hwnd_);
    if (!hdcWindow_) {
        std::cerr << "GetDC failed" << std::endl;
        return false;
    }

    hdcMem_ = CreateCompatibleDC(hdcWindow_);
    if (!hdcMem_) {
        std::cerr << "CreateCompatibleDC failed" << std::endl;
        return false;
    }

    return createDIB(width_, height_);
}

bool WindowCapture::createDIB(int w, int h) {
    if (hDIB_) {
        SelectObject(hdcMem_, (HGDIOBJ)NULL);
        DeleteObject(hDIB_);
        hDIB_ = nullptr;
        bits_ = nullptr;
    }

    ZeroMemory(&bmi_, sizeof(bmi_));
    bmi_.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi_.bmiHeader.biWidth = w;
    bmi_.bmiHeader.biHeight = -h; // top-down
    bmi_.bmiHeader.biPlanes = 1;
    bmi_.bmiHeader.biBitCount = 32;
    bmi_.bmiHeader.biCompression = BI_RGB;

    hDIB_ = CreateDIBSection(hdcWindow_, &bmi_, DIB_RGB_COLORS, &bits_, NULL, 0);
    if (!hDIB_ || !bits_) {
        std::cerr << "CreateDIBSection failed" << std::endl;
        return false;
    }

    SelectObject(hdcMem_, hDIB_);
    width_ = w;
    height_ = h;
    
    std::cout << "Window size: " << width_ << "x" << height_ << std::endl;
    return true;
}

bool WindowCapture::checkResize() {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int newW = rc.right - rc.left;
    int newH = rc.bottom - rc.top;

    if (newW != width_ || newH != height_) {
        std::cout << "Window resized -> " << newW << "x" << newH << std::endl;
        createDIB(newW, newH);
        return true;
    }
    return false;
}

bool WindowCapture::captureFrame(cv::Mat& frame) {
    checkResize(); // 캡처 전 크기 확인

    if (!PrintWindow(hwnd_, hdcMem_, PW_RENDERFULLCONTENT)) {
        return false;
    }

    cv::Mat img(height_, width_, CV_8UC4, bits_);
    cv::cvtColor(img, frame, cv::COLOR_BGRA2BGR);
    return true;
}

void WindowCapture::release() {
    if (hDIB_) {
        SelectObject(hdcMem_, (HGDIOBJ)NULL);
        DeleteObject(hDIB_);
        hDIB_ = nullptr;
    }
    if (hdcMem_) {
        DeleteDC(hdcMem_);
        hdcMem_ = nullptr;
    }
    if (hdcWindow_) {
        ReleaseDC(hwnd_, hdcWindow_);
        hdcWindow_ = nullptr;
    }
}

extern "C" __declspec(dllexport) int run_dwm_capture() {
    // 콘솔을 유니코드 출력으로 설정
    _setmode(_fileno(stdout), _O_U16TEXT);
    _setmode(_fileno(stderr), _O_U16TEXT);

    auto list = WindowCapture::get_list();
    if (list.empty()) {
        std::cerr << "No visible windows found." << std::endl;
        return 1;
    }

    std::cout << "==== Running Windows List ====" << std::endl;
    for (size_t i = 0; i < list.size(); ++i) {
        std::cout << i << ": " << WStringToString(list[i].title) << std::endl;
    }
    std::cout << "=============================" << std::endl;

    std::cout << "Enter the number of the window to capture: ";
    int index = -1;
    std::cin >> index;

    WindowCapture cap;
    if (!cap.select_window(index, list)) return 1;
    
    if (index >= 0 && (size_t)index < list.size()) {
        std::cout << "Selected window: " << WStringToString(list[index].title) << std::endl;
    }

    if (!cap.initialize()) return 1;

    while (true) {
        cv::Mat frame;
        if (cap.captureFrame(frame)) {
            cv::imshow("PrintWindow Capture", frame);
        }

        int key = cv::waitKey(10);
        if (key == 27) break; // ESC 종료
        Sleep(16);
    }

    cap.release();
    cv::destroyAllWindows();
    return 0;
}
