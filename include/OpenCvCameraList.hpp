#pragma once
#include <opencv2/opencv.hpp>
#include <string>
#include <vector>
#include <memory>
#include <mutex>

struct CameraInfo {
    int index;            // 내부 인덱스 (0, 1, 2, …)
    std::string name;     // FriendlyName 또는 "Camera #n"
    int system_index;     // 실제 OpenCV device index
    bool available;       // 열 수 있는지 여부
};

class OpenCvCameraList {
public:
    // 🔹 카메라 목록 스캔 및 캐시 갱신
    static std::vector<CameraInfo> Enumerate(int max_test = 10);

    // 🔹 인덱스로 cv::VideoCapture 열기 (Enumerate() 이후 사용)
    static std::unique_ptr<cv::VideoCapture> Open(int index);

    // 🔹 현재 캐시된 목록 반환
    static std::vector<CameraInfo> GetCachedList();

private:
#ifdef _WIN32
    static std::vector<std::string> EnumerateFriendlyNames();
    static std::string WStringToUtf8(const std::wstring& wstr);
#endif

    static std::vector<CameraInfo> cached_list_;
    static std::mutex list_mutex_;
};
