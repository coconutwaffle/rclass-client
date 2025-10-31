#include "track_manager/OpenCvCameraList.hpp"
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
    bool coInit = SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;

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
                    names.push_back(WStringToUtf8(varName.bstrVal));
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


std::vector<CameraInfo> OpenCvCameraList::Enumerate(int /*max_test*/) {
    std::lock_guard<std::mutex> lock(list_mutex_);
    cached_list_.clear();

#ifdef _WIN32
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    bool coInit = SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;

    ICreateDevEnum* pDevEnum = nullptr;
    IEnumMoniker* pEnum = nullptr;
    hr = CoCreateInstance(CLSID_SystemDeviceEnum, NULL, CLSCTX_INPROC_SERVER,
                          IID_ICreateDevEnum, (void**)&pDevEnum);
    if (FAILED(hr)) {
        if (coInit) CoUninitialize();
        return cached_list_;
    }

    hr = pDevEnum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &pEnum, 0);
    if (hr == S_OK && pEnum) {
        IMoniker* pMoniker = nullptr;
        ULONG cFetched = 0;
        int idx = 0;

        while (pEnum->Next(1, &pMoniker, &cFetched) == S_OK) {
            IPropertyBag* pPropBag;
            if (SUCCEEDED(pMoniker->BindToStorage(0, 0, IID_PPV_ARGS(&pPropBag)))) {

                // FriendlyName 읽기
                VARIANT varName;
                VariantInit(&varName);
                std::wstring wname;
                if (SUCCEEDED(pPropBag->Read(L"FriendlyName", &varName, 0)))
                    wname.assign(varName.bstrVal, SysStringLen(varName.bstrVal));
                VariantClear(&varName);

                bool available = false;

                // 실제 바인딩 가능한지 테스트
                IBaseFilter* pFilter = nullptr;
                HRESULT bindHr = pMoniker->BindToObject(nullptr, nullptr, IID_IBaseFilter, (void**)&pFilter);
                if (SUCCEEDED(bindHr) && pFilter) {
                    available = true;

                    // CLSID 확인
                    CLSID clsid;
                    if (SUCCEEDED(pMoniker->GetClassID(&clsid))) {
                        // OBS VirtualCam CLSID 비교
                        CLSID obsGuid = {};
                        if (SUCCEEDED(CLSIDFromString(L"{D333F0C7-5A44-4F67-92A3-7342F20E2B3C}", &obsGuid))) {
                            if (IsEqualCLSID(clsid, obsGuid)) {
                                available = false; // OBS VirtualCam 제외
                            }
                        }
                    }

                    pFilter->Release();
                }

                // DevicePath 읽기 및 가상 카메라 필터링
                VARIANT varPath;
                VariantInit(&varPath);
                if (SUCCEEDED(pPropBag->Read(L"DevicePath", &varPath, 0))) {
                    std::string devStr = WStringToUtf8(varPath.bstrVal);
                    if (devStr.find("virtual") != std::string::npos ||
                        devStr.find("OBS") != std::string::npos ||
                        devStr.find("snap") != std::string::npos ||
                        devStr.find("ManyCam") != std::string::npos ||
                        devStr.find("dummy") != std::string::npos)
                        available = false;
                    VariantClear(&varPath);
                }

                // FriendlyName에도 필터 적용
                std::string nameUtf8 = WStringToUtf8(wname);
                std::string lowerName = nameUtf8;
                std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);
                if (lowerName.find("obs") != std::string::npos ||
                    lowerName.find("virtual") != std::string::npos ||
                    lowerName.find("dummy") != std::string::npos ||
                    lowerName.find("snap") != std::string::npos)
                    available = false;

                if (available) {
                    CameraInfo info;
                    info.index = idx;
                    info.system_index = idx;
                    info.available = true;
                    info.name = nameUtf8;
                    cached_list_.push_back(info);
                    idx++;
                }

                pPropBag->Release();
            }
            pMoniker->Release();
        }
        pEnum->Release();
    }

    pDevEnum->Release();
    if (coInit) CoUninitialize();
#endif

    return cached_list_;
}

std::unique_ptr<cv::VideoCapture> OpenCvCameraList::Open(int index) {
    std::lock_guard<std::mutex> lock(list_mutex_);
    if (index < 0 || index >= (int)cached_list_.size())
        return nullptr;

    int sys_index = cached_list_[index].system_index;
    auto cap = std::make_unique<cv::VideoCapture>(sys_index, cv::CAP_DSHOW);
    if (!cap->isOpened())
        return nullptr;

    return cap;
}

std::vector<CameraInfo> OpenCvCameraList::GetCachedList() {
    std::lock_guard<std::mutex> lock(list_mutex_);
    return cached_list_;
}
