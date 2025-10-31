#pragma once
#include <vector>
#include <string>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <winrt/base.h>

struct GPUInfo {
    std::wstring name;
    SIZE_T vramMB;
};

class GPUManager {
public:
    GPUManager();

    // GPU 목록 가져오기
    const std::vector<GPUInfo>& listGPUs();

    // 특정 GPU 선택 (index: 0-based)
    bool selectGPU(int index);

    // 선택된 GPU 인덱스 (-1 = 자동 선택)
    int selectedIndex() const { return selectedIndex_; }

    // 선택된 어댑터 포인터 (WinRTCapture가 사용할 수 있도록 노출)
    winrt::com_ptr<IDXGIAdapter> selectedAdapter() const;

private:
    void enumerateGPUs();

    std::vector<GPUInfo> gpuList_;
    std::vector<winrt::com_ptr<IDXGIAdapter>> adapters_;
    int selectedIndex_ = -1;
};
