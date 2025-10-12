#include "OpenCvCameraList.hpp"
#include <iostream>

#ifdef _WIN32
#include <Dshow.h>
#pragma comment(lib, "strmiids")
#endif

std::vector<CameraInfo> OpenCvCameraList::cached_list_;
std::mutex OpenCvCameraList::list_mutex_;

#ifdef _WIN32
std::string OpenCvCameraList::WStringToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return {};
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(),
                                          (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string result(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(),
                        (int)wstr.size(), &result[0], size_needed, NULL, NULL);
    return result;
}

std::vector<std::string> OpenCvCameraList::EnumerateFriendlyNames() {
    std::vector<std::string> names;

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    bool coInit = SUCCEEDED(hr);

    ICreateDevEnum* pDevEnum = nullptr;
    IEnumMoniker* pEnum = nullptr;

    hr = CoCreateInstance(CLSID_SystemDeviceEnum, NULL, CLSCTX_INPROC_SERVER,
                          IID_ICreateDevEnum, (void**)&pDevEnum);
    if (FAILED(hr)) {
        if (coInit) CoUninitialize();
        return names;
    }

    hr = pDevEnum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &pEnum, 0);
    if (hr == S_OK && pEnum) {
        IMoniker* pMoniker = nullptr;
        ULONG cFetched = 0;

        while (pEnum->Next(1, &pMoniker, &cFetched) == S_OK) {
            IPropertyBag* pPropBag;
            if (SUCCEEDED(pMoniker->BindToStorage(0, 0, IID_PPV_ARGS(&pPropBag)))) {
                VARIANT varName;
                VariantInit(&varName);
                if (SUCCEEDED(pPropBag->Read(L"FriendlyName", &varName, 0))) {
                    std::wstring wname(varName.bstrVal, SysStringLen(varName.bstrVal));
                    names.push_back(WStringToUtf8(wname));
                }
                VariantClear(&varName);
                pPropBag->Release();
            }
            pMoniker->Release();
        }
        pEnum->Release();
    }

    pDevEnum->Release();
    if (coInit) CoUninitialize();

    return names;
}
#endif

std::vector<CameraInfo> OpenCvCameraList::Enumerate(int max_test) {
    std::lock_guard<std::mutex> lock(list_mutex_);
    cached_list_.clear();

#ifdef _WIN32
    auto friendly_names = EnumerateFriendlyNames();
#endif

    for (int sys_index = 0; sys_index < max_test; ++sys_index) {
        cv::VideoCapture cap(sys_index);
        if (!cap.isOpened()) {
            // 더 이상 연결된 카메라가 없으면 중단
            break;
        }

        cv::Mat frame;
        bool ok = cap.read(frame);
        cap.release();

        CameraInfo info;
        info.index = static_cast<int>(cached_list_.size());
        info.system_index = sys_index;
        info.available = ok;

#ifdef _WIN32
        if (sys_index < (int)friendly_names.size())
            info.name = friendly_names[sys_index];
        else
            info.name = "Camera #" + std::to_string(info.index);
#else
        info.name = "Camera #" + std::to_string(info.index);
#endif

        cached_list_.push_back(info);
    }

    return cached_list_;
}

std::unique_ptr<cv::VideoCapture> OpenCvCameraList::Open(int index) {
    std::lock_guard<std::mutex> lock(list_mutex_);
    if (index < 0 || index >= (int)cached_list_.size())
        return nullptr;

    int sys_index = cached_list_[index].system_index;
    auto cap = std::make_unique<cv::VideoCapture>(sys_index);

    if (!cap->isOpened())
        return nullptr;

    return cap;
}

std::vector<CameraInfo> OpenCvCameraList::GetCachedList() {
    std::lock_guard<std::mutex> lock(list_mutex_);
    return cached_list_;
}
