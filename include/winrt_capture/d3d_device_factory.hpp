#pragma once
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <winrt/base.h>
#include <string>
#include <iostream>

struct D3DDeviceResult {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL featureLevel{};
    bool isWarp = false; // CPU fallback 여부
};

class D3DDeviceFactory {
public:
    static D3DDeviceResult createFromAdapter(winrt::com_ptr<IDXGIAdapter> adapter = nullptr);
};
