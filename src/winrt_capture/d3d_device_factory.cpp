#include "winrt_capture/d3d_device_factory.hpp"

D3DDeviceResult D3DDeviceFactory::createFromAdapter(winrt::com_ptr<IDXGIAdapter> adapter) {
    D3DDeviceResult result{};
    HRESULT hr = E_FAIL;
    D3D_FEATURE_LEVEL fl{};
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

    // GPU 이름 로깅용
    std::wstring gpuName = L"(Unknown GPU)";
    if (adapter) {
        DXGI_ADAPTER_DESC desc{};
        adapter->GetDesc(&desc);
        gpuName = desc.Description;
    }

    std::wcout << L"[INFO] Trying to create D3D11 device on: " << gpuName << std::endl;

    hr = D3D11CreateDevice(
        adapter ? adapter.get() : nullptr,
        adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        nullptr, 0,
        D3D11_SDK_VERSION,
        result.device.put(),
        &fl,
        result.context.put()
    );

    if (SUCCEEDED(hr)) {
        result.featureLevel = fl;
        result.isWarp = false;
        std::wcout << L"[INFO] D3D11 device created successfully (FeatureLevel 0x"
                   << std::hex << static_cast<int>(fl) << std::dec << L")" << std::endl;
        return result;
    }

    // Fallback to WARP (CPU)
    std::wcerr << L"[WARN] Failed to create hardware device (hr=0x"
               << std::hex << static_cast<unsigned>(hr) << std::dec
               << L"). Falling back to WARP..." << std::endl;

    hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_WARP,
        nullptr,
        flags,
        nullptr, 0,
        D3D11_SDK_VERSION,
        result.device.put(),
        &fl,
        result.context.put()
    );

    if (SUCCEEDED(hr)) {
        result.featureLevel = fl;
        result.isWarp = true;
        std::wcout << L"[INFO] D3D11 device created using CPU (WARP) fallback." << std::endl;
    } else {
        std::wcerr << L"[ERROR] Failed to create any D3D11 device. hr=0x"
                   << std::hex << static_cast<unsigned>(hr) << std::dec << std::endl;
    }

    return result;
}
