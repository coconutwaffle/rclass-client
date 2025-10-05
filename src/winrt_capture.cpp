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

// WinRT (C++/WinRT)
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include "capture_targets.hpp"
#include "gpu_manager.hpp"
#include "d3d_device_factory.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "runtimeobject.lib")

namespace wg = winrt::Windows::Graphics;
namespace wgc = winrt::Windows::Graphics::Capture;
namespace wgd3 = winrt::Windows::Graphics::DirectX::Direct3D11;
namespace wf = winrt::Windows::Foundation;

using winrt::com_ptr;
enum class CaptureTargetType { Window, Monitor };

struct WinRTCapture::Impl {
    HWND selectedWindow{};
    HMONITOR selectedMonitor = nullptr;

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
    GPUManager gpuManager;

    std::function<void(const cv::Mat&)> onFrameMat;
    std::function<void(winrt::com_ptr<ID3D11Texture2D>)> onFrameTex;

    // Initialization helpers
    bool createD3DDevice();
    bool createWinRTDevice();
    bool createCaptureItem(CaptureTargetType type);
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
    auto& windows = CaptureTargets::listWindows();
    for (auto& w : windows)
        outList.push_back(w.title);
    return !outList.empty();
}

bool WinRTCapture::getMonitorList(std::vector<std::wstring>& outList) {
    outList.clear();
    auto& mons = CaptureTargets::listMonitors();
    for (auto& m : mons)
        outList.push_back(m.name);
    return !outList.empty();
}

bool WinRTCapture::selectWindow(int index) {
    auto hwnd = CaptureTargets::selectWindow(index);
    if (!hwnd) return false;
    impl_->selectedWindow = hwnd;
    impl_->selectedMonitor = nullptr;
    return true;
}

bool WinRTCapture::selectMonitor(int index) {
    auto hmon = CaptureTargets::selectMonitor(index);
    if (!hmon) return false;
    impl_->selectedMonitor = hmon;
    impl_->selectedWindow = nullptr;
    return true;
}

bool WinRTCapture::Impl::createD3DDevice() {
    auto adapter = gpuManager.selectedAdapter();
    auto result = D3DDeviceFactory::createFromAdapter(adapter);

    if (!result.device) {
        std::wcerr << L"[ERROR] Failed to create any D3D11 device." << std::endl;
        return false;
    }

    d3dDevice = result.device;
    d3dContext = result.context;

    std::wcout << L"[INFO] Using "
               << (result.isWarp ? L"WARP (CPU)" : L"Hardware GPU")
               << L" device.\n";
    return true;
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

bool WinRTCapture::Impl::createCaptureItem(CaptureTargetType type) {
    try {
        com_ptr<IGraphicsCaptureItemInterop> interop;
        const winrt::hstring classId{ L"Windows.Graphics.Capture.GraphicsCaptureItem" };

        // Activation Factory 가져오기
        HRESULT hr = ::RoGetActivationFactory(
            reinterpret_cast<HSTRING>(winrt::get_abi(classId)),
            __uuidof(IGraphicsCaptureItemInterop),
            interop.put_void()
        );
        if (FAILED(hr)) {
            std::wcerr << L"[ERROR] RoGetActivationFactory failed. hr=0x"
                       << std::hex << (unsigned)hr << std::dec << std::endl;
            return false;
        }

        wgc::GraphicsCaptureItem newItem{ nullptr };

        // 🎯 Window / Monitor 타입에 따라 분기
        switch (type) {
        case CaptureTargetType::Window:
            hr = interop->CreateForWindow(
                selectedWindow,
                winrt::guid_of<wgc::GraphicsCaptureItem>(),
                winrt::put_abi(newItem)
            );
            if (FAILED(hr)) {
                std::wcerr << L"[ERROR] CreateForWindow failed. hr=0x"
                           << std::hex << (unsigned)hr << std::dec << std::endl;
                return false;
            }
            break;

        case CaptureTargetType::Monitor:
            hr = interop->CreateForMonitor(
                selectedMonitor,
                winrt::guid_of<wgc::GraphicsCaptureItem>(),
                winrt::put_abi(newItem)
            );
            if (FAILED(hr)) {
                std::wcerr << L"[ERROR] CreateForMonitor failed. hr=0x"
                           << std::hex << (unsigned)hr << std::dec << std::endl;
                return false;
            }
            break;
        }

        item = newItem;
        return item != nullptr;
    }
    catch (const winrt::hresult_error& e) {
        std::wcerr << L"[EXCEPTION] createCaptureItem: " << e.message().c_str() << std::endl;
        return false;
    }
    catch (const std::exception& e) {
        std::wcerr << L"[EXCEPTION] createCaptureItem: " << e.what() << std::endl;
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
        if (!impl_) {
            std::wcerr << L"[ERROR] Impl is null.\n";
            return false;
        }
        if (!impl_->selectedWindow && !impl_->selectedMonitor) {
            std::wcerr << L"[ERROR] No window or monitor selected.\n";
            return false;
        }

        if (!impl_->createD3DDevice()) {
            std::wcerr << L"[ERROR] createD3DDevice() failed.\n";
            return false;
        }

        if (!impl_->createWinRTDevice()) {
            std::wcerr << L"[ERROR] createWinRTDevice() failed.\n";
            return false;
        }

        bool ok = false;
        if (impl_->selectedWindow) {
            ok = impl_->createCaptureItem(CaptureTargetType::Window);
        } else if (impl_->selectedMonitor) {
            ok = impl_->createCaptureItem(CaptureTargetType::Monitor);
        }

        if (!ok) {
            std::wcerr << L"[ERROR] Failed to create capture item.\n";
            return false;
        }

        auto size = impl_->item.Size();
        impl_->width_ = size.Width;
        impl_->height_ = size.Height;

        if (impl_->width_ == 0 || impl_->height_ == 0) {
            std::wcerr << L"[ERROR] Invalid capture size (0x0).\n";
            return false;
        }

        if (!impl_->createCaptureSession()) {
            std::wcerr << L"[ERROR] createCaptureSession() failed.\n";
            return false;
        }

        return true;
    }
    catch (winrt::hresult_error const& e) {
        std::wcerr << L"[EXCEPTION] initialize(): " << e.message().c_str() << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::wcerr << L"[EXCEPTION] initialize(): " << e.what() << std::endl;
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

#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <locale>
#include <codecvt>

int run_winrt_capture() {
    // UTF-8 콘솔 모드
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    _setmode(_fileno(stdout), _O_TEXT);
    _setmode(_fileno(stderr), _O_TEXT);

    auto to_utf8 = [](const std::wstring& wstr) {
        std::wstring_convert<std::codecvt_utf8<wchar_t>> conv;
        return conv.to_bytes(wstr);
    };

    WinRTCapture cap;
    std::cout << "1. 창 캡처\n2. 전체 화면 캡처\n선택: ";
    int mode;
    std::cin >> mode;

    if (mode == 1) {
        std::vector<std::wstring> list;
        if (!cap.getWindowList(list) || list.empty()) {
            std::cerr << "[ERROR] 창 목록을 가져오지 못했습니다.\n";
            return 1;
        }

        std::cout << "==== 실행 중인 창 목록 ====\n";
        for (size_t i = 0; i < list.size(); ++i)
            std::cout << i << ": " << to_utf8(list[i]) << "\n";
        std::cout << "==========================\n";

        std::cout << "캡처할 창 번호: ";
        int idx;
        std::cin >> idx;

        if (idx < 0 || static_cast<size_t>(idx) >= list.size()) {
            std::cerr << "[ERROR] 잘못된 인덱스입니다.\n";
            return 1;
        }

        if (!cap.selectWindow(idx)) {
            std::cerr << "[ERROR] 창 선택 실패.\n";
            return 1;
        }
    }
    else if (mode == 2) {
        std::vector<std::wstring> mons;
        if (!cap.getMonitorList(mons) || mons.empty()) {
            std::cerr << "[ERROR] 모니터 목록을 가져오지 못했습니다.\n";
            return 1;
        }

        std::cout << "==== 연결된 모니터 목록 ====\n";
        for (size_t i = 0; i < mons.size(); ++i)
            std::cout << i << ": " << to_utf8(mons[i]) << "\n";
        std::cout << "==========================\n";

        std::cout << "캡처할 모니터 번호: ";
        int idx;
        std::cin >> idx;

        if (idx < 0 || static_cast<size_t>(idx) >= mons.size()) {
            std::cerr << "[ERROR] 잘못된 인덱스입니다.\n";
            return 1;
        }

        if (!cap.selectMonitor(idx)) {
            std::cerr << "[ERROR] 모니터 선택 실패.\n";
            return 1;
        }
    }
    else {
        std::cerr << "[ERROR] 잘못된 모드 선택입니다. (1 또는 2)\n";
        return 1;
    }

    if (!cap.initialize()) {
        std::cerr << "[ERROR] 초기화 실패.\n";
        return 1;
    }

    // onFrame 콜백 설정
    cap.setOnFrame([](const cv::Mat& frame) {
        if (!frame.empty()) {
            cv::imshow("WinRT Async Capture", frame);
            cv::waitKey(1);
        }
    });

    std::cout << "ESC를 누르면 종료됩니다.\n";
    while (cv::waitKey(10) != 27);

    cap.stopAsync();
    cap.release();
    cv::destroyAllWindows();
    return 0;
}