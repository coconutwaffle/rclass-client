#include "winrt_capture.hpp"
#include <thread>
#include <atomic>
#include <functional>

#include <opencv2/opencv.hpp>

#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <roapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <io.h>
#include <fcntl.h>

// WinRT (C++/WinRT)
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "runtimeobject.lib")

namespace wg = winrt::Windows::Graphics;
namespace wgc = winrt::Windows::Graphics::Capture;
namespace wgd3 = winrt::Windows::Graphics::DirectX::Direct3D11;
namespace wf = winrt::Windows::Foundation;

using winrt::com_ptr;

struct WinRTCapture::Impl {
    HWND hwnd_{};
    std::vector<HWND> windowHandles;

    // GPU 선택 관련
    std::vector<winrt::com_ptr<IDXGIAdapter>> adapters;
    int selectedGPUIndex = -1;  // -1이면 기본 (자동 선택)

    // WinRT objects
    wgc::GraphicsCaptureItem item{ nullptr };
    wgd3::IDirect3DDevice    winrtDevice{ nullptr };

    // D3D11
    com_ptr<ID3D11Device>        d3dDevice;
    com_ptr<ID3D11DeviceContext> d3dContext;

    // Capture pipeline
    wgc::Direct3D11CaptureFramePool framePool{ nullptr };
    wgc::GraphicsCaptureSession     session{ nullptr };

    // Size
    int width_{}, height_{};

    // Staging texture for CPU readback
    com_ptr<ID3D11Texture2D> staging;

    // GPU 관련 메서드
    void listGPU();
    bool selectGPU(int index);

    std::function<void(const cv::Mat&)> onFrameMat;
    std::function<void(winrt::com_ptr<ID3D11Texture2D>)> onFrameTex;
    std::atomic<bool> running{ false };
    std::thread captureThread;

    void asyncLoop();

    // Initialization helpers
    bool createD3DDevice();
    bool createWinRTDevice();
    bool createCaptureItem();
    bool createCaptureSession();

    // Frame capture helpers
    com_ptr<ID3D11Texture2D> getTextureFromFrame(wgc::Direct3D11CaptureFrame const& frame);
    bool copyTextureToMat(ID3D11Texture2D* srcTex, cv::Mat& mat);

    void recreateFramePoolIfNeeded(wgc::Direct3D11CaptureFrame const& frame);
    bool ensureStaging(ID3D11Texture2D* srcTex);
};

WinRTCapture::WinRTCapture() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    impl_ = std::make_unique<Impl>();
}

WinRTCapture::~WinRTCapture() {
    release();
    winrt::uninit_apartment();
}

WinRTCapture::WinRTCapture(WinRTCapture&&) noexcept = default;
WinRTCapture& WinRTCapture::operator=(WinRTCapture&&) noexcept = default;

bool WinRTCapture::getWindowList(std::vector<std::wstring>& outList) {
    outList.clear();
    if (!impl_) return false;

    impl_->windowHandles.clear();

    auto data = std::make_pair(&outList, &impl_->windowHandles);

    EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        auto [titles, handles] = *reinterpret_cast<std::pair<
            std::vector<std::wstring>*, std::vector<HWND>*>*>(lParam);

        if (!IsWindowVisible(hwnd))
            return TRUE;

        constexpr int max_title_length = 256;
        wchar_t title[max_title_length];
        if (GetWindowTextW(hwnd, title, max_title_length) > 0) {
            titles->push_back(title);
            handles->push_back(hwnd);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&data));

    return !outList.empty();
}



bool WinRTCapture::selectWindow(int index) {
    if (!impl_) return false;

    const auto& handles = impl_->windowHandles;
    if (index < 0 || static_cast<size_t>(index) >= handles.size())
        return false;

    impl_->hwnd_ = handles[index];
    return impl_->hwnd_ != nullptr;
}


bool WinRTCapture::Impl::createD3DDevice() {
    HRESULT hr = E_FAIL;
    D3D_FEATURE_LEVEL fl{};
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

    // 1️⃣ DXGI 팩토리 생성
    com_ptr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())))) {
        std::wcerr << L"[ERROR] Failed to create DXGIFactory1." << std::endl;
        return false;
    }

    // 2️⃣ 모든 GPU 나열
    std::vector<com_ptr<IDXGIAdapter>> adapters;
    com_ptr<IDXGIAdapter> adapter;
    for (UINT i = 0;; ++i) {
        com_ptr<IDXGIAdapter> cur;
        if (factory->EnumAdapters(i, cur.put()) == DXGI_ERROR_NOT_FOUND)
            break;
        adapters.push_back(cur);
    }

    // 3️⃣ 선택 로직
    com_ptr<IDXGIAdapter> selected;
    if (selectedGPUIndex >= 0 && selectedGPUIndex < (int)adapters.size()) {
        selected = adapters[selectedGPUIndex];
    } else {
        SIZE_T maxVRAM = 0;
        for (auto& cur : adapters) {
            DXGI_ADAPTER_DESC desc{};
            cur->GetDesc(&desc);
            if (desc.DedicatedVideoMemory > maxVRAM) {
                maxVRAM = desc.DedicatedVideoMemory;
                selected = cur;
            }
        }
    }

    // 4️⃣ GPU 생성 시도
    if (selected) {
        DXGI_ADAPTER_DESC desc{};
        selected->GetDesc(&desc);

        std::wcout << L"[INFO] Trying to create D3D11 device on GPU: "
                   << desc.Description << std::endl;

        hr = D3D11CreateDevice(
            selected.get(),
            D3D_DRIVER_TYPE_UNKNOWN,  // adapter를 쓸 땐 반드시 UNKNOWN
            nullptr,
            flags,
            nullptr, 0,
            D3D11_SDK_VERSION,
            d3dDevice.put(),
            &fl,
            d3dContext.put()
        );

        if (SUCCEEDED(hr)) {
            std::wcout << L"[INFO] D3D11 device created successfully on "
                       << desc.Description << L" (FeatureLevel 0x"
                       << std::hex << (int)fl << std::dec << L")" << std::endl;
            return true;
        }

        std::wcerr << L"[WARN] Failed to create device on GPU "
                   << desc.Description << L" (hr=0x"
                   << std::hex << (unsigned)hr << std::dec << L"). Falling back to CPU..." << std::endl;
    }

    // 5️⃣ CPU (WARP) fallback
    hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_WARP,
        nullptr,
        flags,
        nullptr, 0,
        D3D11_SDK_VERSION,
        d3dDevice.put(),
        &fl,
        d3dContext.put()
    );

    if (SUCCEEDED(hr)) {
        std::wcout << L"[INFO] D3D11 device created using CPU (WARP) fallback. FeatureLevel 0x"
                   << std::hex << (int)fl << std::dec << std::endl;
        return true;
    }

    std::wcerr << L"[ERROR] Failed to create any D3D11 device. hr=0x"
               << std::hex << (unsigned)hr << std::dec << std::endl;
    return false;
}






bool WinRTCapture::Impl::createWinRTDevice() {
    try {
        com_ptr<IDXGIDevice> dxgi;
        d3dDevice.as(dxgi);
        wf::IInspectable inspectable{ nullptr };
        HRESULT hr = ::CreateDirect3D11DeviceFromDXGIDevice(
            dxgi.get(),
            reinterpret_cast<IInspectable**>(winrt::put_abi(inspectable))
        );
        if (FAILED(hr)) return false;
        winrtDevice = inspectable.as<wgd3::IDirect3DDevice>();
        return winrtDevice != nullptr;
    }
    catch (winrt::hresult_error const& e) {
        std::wcerr << L"Error in createWinRTDevice: " << e.message().c_str() << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::wcerr << L"Error in createWinRTDevice: " << e.what() << std::endl;
        return false;
    }
}

bool WinRTCapture::Impl::createCaptureItem() {
    try {
        com_ptr<IGraphicsCaptureItemInterop> interop;
        const winrt::hstring classId{ L"Windows.Graphics.Capture.GraphicsCaptureItem" };
        HRESULT hr = ::RoGetActivationFactory(
            reinterpret_cast<HSTRING>(winrt::get_abi(classId)),
            __uuidof(IGraphicsCaptureItemInterop),
            interop.put_void()
        );
        if (FAILED(hr)) return false;

        wgc::GraphicsCaptureItem newItem{ nullptr };
        hr = interop->CreateForWindow(
            hwnd_,
            winrt::guid_of<wgc::GraphicsCaptureItem>(),
            winrt::put_abi(newItem)
        );
        if (FAILED(hr)) return false;
        item = newItem;
        return item != nullptr;
    }
    catch (winrt::hresult_error const& e) {
        std::wcerr << L"Error in createCaptureItem: " << e.message().c_str() << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::wcerr << L"Error in createCaptureItem: " << e.what() << std::endl;
        return false;
    }
}

bool WinRTCapture::Impl::createCaptureSession() {
    try {
        framePool = wgc::Direct3D11CaptureFramePool::Create(
            winrtDevice,
            wg::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
            4, // buffers
            item.Size()
        );
        if (!framePool) return false;

        session = framePool.CreateCaptureSession(item);
        if (!session) return false;

        try {
            session.IsBorderRequired(false);
        }
        catch (winrt::hresult_error const&) {
            // This can fail if the app doesn't have the required permissions.
            // In that case, the border will remain, but capture will still work.
        }

        framePool.FrameArrived([this](auto&, auto&) {
            try {
                auto frame = framePool.TryGetNextFrame();
                if (!frame) return;

                recreateFramePoolIfNeeded(frame);
                auto tex = getTextureFromFrame(frame);
                if (!tex) return;

                // GPU Texture 콜백 (zero-copy)
                if (onFrameTex) {
                    onFrameTex(tex);
                }

                // CPU Mat 콜백
                if (onFrameMat) {
                    cv::Mat mat;
                    if (copyTextureToMat(tex.get(), mat))
                        onFrameMat(mat);
                }
            }
            catch (const winrt::hresult_error& e) {
                std::wcerr << L"[FrameArrived] " << e.message().c_str() << std::endl;
            }
        });

        session.StartCapture();
        return true;
    }
    catch (winrt::hresult_error const& e) {
        std::wcerr << L"Error in createCaptureSession: " << e.message().c_str() << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::wcerr << L"Error in createCaptureSession: " << e.what() << std::endl;
        return false;
    }
}

bool WinRTCapture::initialize() {
    try {
        if (!impl_ || !impl_->hwnd_) return false;

        if (!impl_->createD3DDevice() ||
            !impl_->createWinRTDevice() ||
            !impl_->createCaptureItem()) {
            return false;
        }

        auto size = impl_->item.Size();
        impl_->width_ = size.Width;
        impl_->height_ = size.Height;

        if (impl_->width_ == 0 || impl_->height_ == 0) return false;

        if (!impl_->createCaptureSession()) {
            return false;
        }

        return true;
    }
    catch (winrt::hresult_error const& e) {
        std::wcerr << L"Error in initialize: " << e.message().c_str() << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::wcerr << L"Error in initialize: " << e.what() << std::endl;
        return false;
    }
}

void WinRTCapture::Impl::recreateFramePoolIfNeeded(wgc::Direct3D11CaptureFrame const& frame) {
    auto sz = frame.ContentSize();
    if (sz.Width != width_ || sz.Height != height_) {
        try {
            width_ = sz.Width;
            height_ = sz.Height;
            framePool.Recreate(
                winrtDevice,
                wg::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                2,
                sz
            );
            staging = nullptr;
        }
        catch (winrt::hresult_error const& e) {
            std::wcerr << L"Failed to recreate frame pool: " << e.message().c_str() << std::endl;
        }
    }
}

bool WinRTCapture::Impl::ensureStaging(ID3D11Texture2D* srcTex) {
    D3D11_TEXTURE2D_DESC desc{};
    srcTex->GetDesc(&desc);
    if (staging) {
        D3D11_TEXTURE2D_DESC cur{};
        staging->GetDesc(&cur);
        if (cur.Width == desc.Width && cur.Height == desc.Height && cur.Format == desc.Format) {
            return true;
        }
        staging = nullptr;
    }
    D3D11_TEXTURE2D_DESC sdesc = desc;
    sdesc.Usage = D3D11_USAGE_STAGING;
    sdesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sdesc.BindFlags = 0;
    sdesc.MiscFlags = 0;
    return SUCCEEDED(d3dDevice->CreateTexture2D(&sdesc, nullptr, staging.put()));
}

com_ptr<ID3D11Texture2D> WinRTCapture::Impl::getTextureFromFrame(wgc::Direct3D11CaptureFrame const& frame) {
    try {
        auto surface = frame.Surface();
        com_ptr<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
        surface.as(access);
        com_ptr<ID3D11Texture2D> srcTex;
        if (FAILED(access->GetInterface(__uuidof(ID3D11Texture2D), srcTex.put_void()))) {
            return nullptr;
        }
        return srcTex;
    }
    catch (winrt::hresult_error const& e) {
        std::wcerr << L"Error in getTextureFromFrame: " << e.message().c_str() << std::endl;
        return nullptr;
    }
    catch (std::exception const& e) {
        std::wcerr << L"Error in getTextureFromFrame: " << e.what() << std::endl;
        return nullptr;
    }
}

bool WinRTCapture::Impl::copyTextureToMat(ID3D11Texture2D* srcTex, cv::Mat& mat) {
    try {
        if (!ensureStaging(srcTex)) return false;

        D3D11_TEXTURE2D_DESC desc{};
        srcTex->GetDesc(&desc);

        d3dContext->CopyResource(staging.get(), srcTex);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(d3dContext->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            return false;
        }

        struct D3DMapGuard {
            ID3D11DeviceContext* context;
            ID3D11Resource* resource;
            ~D3DMapGuard() { context->Unmap(resource, 0); }
        } guard{ d3dContext.get(), staging.get() };

        cv::Mat bgra(desc.Height, desc.Width, CV_8UC4, mapped.pData, mapped.RowPitch);
        cv::cvtColor(bgra, mat, cv::COLOR_BGRA2BGR);

        return true;
    }
    catch (winrt::hresult_error const& e) {
        std::wcerr << L"Error in copyTextureToMat: " << e.message().c_str() << std::endl;
        return false;
    }
    catch (const cv::Exception& e) {
        std::wcerr << L"OpenCV Error in copyTextureToMat: " << e.what() << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::wcerr << L"Error in copyTextureToMat: " << e.what() << std::endl;
        return false;
    }
}

void WinRTCapture::release() {
    if (!impl_) return;
    if (impl_->session) { impl_->session.Close(); impl_->session = nullptr; }
    if (impl_->framePool) { impl_->framePool.Close(); impl_->framePool = nullptr; }
    impl_->staging = nullptr;
    impl_->item = nullptr;
    impl_->winrtDevice = nullptr;
    impl_->d3dContext = nullptr;
    impl_->d3dDevice = nullptr;
    impl_.reset();
}

void WinRTCapture::Impl::listGPU() {
    com_ptr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())))) {
        std::wcerr << L"[ERROR] Failed to create DXGIFactory1." << std::endl;
        return;
    }

    adapters.clear();
    for (UINT i = 0;; ++i) {
        com_ptr<IDXGIAdapter> adapter;
        if (factory->EnumAdapters(i, adapter.put()) == DXGI_ERROR_NOT_FOUND)
            break;

        DXGI_ADAPTER_DESC desc{};
        adapter->GetDesc(&desc);

        adapters.push_back(adapter);
        std::wcout << L"[" << i << L"] " << desc.Description
                   << L" | VRAM: " << (desc.DedicatedVideoMemory / (1024 * 1024)) << L" MB"
                   << std::endl;
    }

    if (adapters.empty()) {
        std::wcout << L"[INFO] No GPUs found (only WARP available)." << std::endl;
    }
}

bool WinRTCapture::Impl::selectGPU(int index) {
    if (index < -1 || index >= static_cast<int>(adapters.size())) {
        std::wcerr << L"[WARN] Invalid GPU index (" << index << L"). Using auto-select." << std::endl;
        selectedGPUIndex = -1;
        return false;
    }

    selectedGPUIndex = index;
    if (index == -1) {
        std::wcout << L"[INFO] Auto-selecting GPU with largest VRAM." << std::endl;
    } else {
        DXGI_ADAPTER_DESC desc{};
        adapters[index]->GetDesc(&desc);
        std::wcout << L"[INFO] Selected GPU [" << index << L"]: " << desc.Description << std::endl;
    }
    return true;
}

void WinRTCapture::setOnFrame(std::function<void(const cv::Mat&)> callback) {
    if (!impl_) return;
    impl_->onFrameMat = std::move(callback);
}
void WinRTCapture::setOnFrame(std::function<void(winrt::com_ptr<ID3D11Texture2D>)> callback) {
    if (!impl_) return;
    impl_->onFrameTex = std::move(callback);
}
void WinRTCapture::stopAsync() {
    if (!impl_) return;
    if (impl_->session) {
        impl_->session.Close();
        impl_->session = nullptr;
    }
    if (impl_->framePool) {
        impl_->framePool.Close();
        impl_->framePool = nullptr;
    }
}

int run_winrt_capture() {
    _setmode(_fileno(stdout), _O_U16TEXT);
    _setmode(_fileno(stderr), _O_U16TEXT);

    WinRTCapture cap;
    std::vector<std::wstring> list;

    if (!cap.getWindowList(list)) {
        std::wcerr << L"창 목록을 가져오지 못했습니다.\n";
        return 1;
    }

    std::wcout << L"==== 실행 중인 창 목록 ====\n";
    for (size_t i = 0; i < list.size(); ++i)
        std::wcout << i << L": " << list[i] << L"\n";
    std::wcout << L"==========================\n";

    std::wcout << L"캡처할 창 번호: ";
    int idx;
    std::wcin >> idx;

    if (!cap.selectWindow(idx)) {
        std::wcerr << L"잘못된 인덱스입니다.\n";
        return 1;
    }

    if (!cap.initialize()) {
        std::wcerr << L"초기화 실패.\n";
        return 1;
    }

    // onFrame 콜백 설정
    cap.setOnFrame([](const cv::Mat& frame) {
        if (!frame.empty()) {
            cv::imshow("WinRT Async Capture", frame);
            cv::waitKey(1);
        }
    });

    std::wcout << L"ESC를 누르면 종료됩니다.\n";
    while (cv::waitKey(10) != 27);

    cap.stopAsync();
    cap.release();
    return 0;
}