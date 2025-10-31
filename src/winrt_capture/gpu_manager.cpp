#include "winrt_capture/gpu_manager.hpp"
#include <iostream>

GPUManager::GPUManager() {
    enumerateGPUs();
}

void GPUManager::enumerateGPUs() {
    adapters_.clear();
    gpuList_.clear();

    winrt::com_ptr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())))) {
        std::wcerr << L"[ERROR] Failed to create DXGIFactory1." << std::endl;
        return;
    }

    for (UINT i = 0;; ++i) {
        winrt::com_ptr<IDXGIAdapter> adapter;
        if (factory->EnumAdapters(i, adapter.put()) == DXGI_ERROR_NOT_FOUND)
            break;

        DXGI_ADAPTER_DESC desc{};
        adapter->GetDesc(&desc);

        adapters_.push_back(adapter);
        gpuList_.push_back({
            desc.Description,
            desc.DedicatedVideoMemory / (1024 * 1024)
        });
    }
}

const std::vector<GPUInfo>& GPUManager::listGPUs() {
    return gpuList_;
}

bool GPUManager::selectGPU(int index) {
    if (index < -1 || index >= static_cast<int>(adapters_.size())) {
        std::wcerr << L"[WARN] Invalid GPU index (" << index << L"). Using auto-select." << std::endl;
        selectedIndex_ = -1;
        return false;
    }

    selectedIndex_ = index;
    if (index == -1) {
        std::wcout << L"[INFO] Auto-selecting GPU with largest VRAM." << std::endl;
    } else {
        std::wcout << L"[INFO] Selected GPU [" << index << L"]: "
                   << gpuList_[index].name
                   << L" (" << gpuList_[index].vramMB << L" MB VRAM)"
                   << std::endl;
    }
    return true;
}

winrt::com_ptr<IDXGIAdapter> GPUManager::selectedAdapter() const {
    if (selectedIndex_ >= 0 && selectedIndex_ < static_cast<int>(adapters_.size()))
        return adapters_[selectedIndex_];
    return nullptr;
}
