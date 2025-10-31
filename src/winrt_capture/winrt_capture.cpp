#include "winrt_capture/winrt_capture.hpp"
#include <thread>
#include <atomic>
#include <functional>
#include <iostream>
#include <string>
#include <mutex>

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

#include "winrt_capture/capture_targets.hpp"
#include "winrt_capture/gpu_manager.hpp"
#include "winrt_capture/d3d_device_factory.hpp"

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

struct WinRTCapture::Impl : std::enable_shared_from_this<WinRTCapture::Impl> {
    HWND selectedWindow{};
    HMONITOR selectedMonitor = nullptr;

    // GPU 선택 관련
    std::vector<winrt::com_ptr<IDXGIAdapter>> adapters;

    // WinRT objects
    wgc::GraphicsCaptureItem item{ nullptr };
    wgd3::IDirect3DDevice    winrtDevice{ nullptr };

    // D3D11
    com_ptr<ID3D11Device>        d3dDevice;
    com_ptr<ID3D11DeviceContext> d3dContext;

    // Capture pipeline
    wgc::Direct3D11CaptureFramePool framePool{ nullptr };
    wgc::GraphicsCaptureSession     session{ nullptr };
    std::atomic<bool> running{false};

    // Staging texture for CPU readback
    com_ptr<ID3D11Texture2D> staging;
    std::mutex stagingMutex;

    // GPU 관련 메서드
    GPUManager gpuManager;

    std::function<void(const cv::Mat&)> onFrameMat;
    std::function<void(winrt::com_ptr<ID3D11Texture2D>)> onFrameTex;

    // Size Frame
    std::mutex sizeLock;
    int width_{}, height_{};
    std::atomic<bool> needRecreate{ false };
    cv::Mat latestFrame;
    std::mutex frameMutex;
    std::atomic<bool> hasNewFrame{ false };
    std::atomic<uint64_t> frameCounter{0};
    winrt::event_token frameArrivedToken{};
    PixelFormat pixelFormat = PixelFormat::Unknown;

    // Initialization helpers
    bool createD3DDevice();
    bool createWinRTDevice();
    bool createCaptureItem(CaptureTargetType type);
    bool createCaptureSession();

    // Frame capture helpers
    com_ptr<ID3D11Texture2D> getTextureFromFrame(wgc::Direct3D11CaptureFrame const& frame);
    bool copyTextureToMat(ID3D11Texture2D* srcTex, cv::Mat& mat);

    void recreateFramePoolIfNeeded();
    bool ensureStaging(ID3D11Texture2D* srcTex);
};

WinRTCapture::WinRTCapture() {
    impl_ = std::make_shared<Impl>();
}

WinRTCapture::~WinRTCapture() {
    release();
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
        std::cerr << "[ERROR] Failed to create any D3D11 device." << std::endl;
        return false;
    }

    d3dDevice = result.device;
    d3dContext = result.context;

    std::cout << "[INFO] Using "
               << (result.isWarp ? "WARP (CPU)" : "Hardware GPU")
               << " device.\n";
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
        std::cerr << "Error in createWinRTDevice: " << winrt::to_string(e.message()) << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::cerr << "Error in createWinRTDevice: " << e.what() << std::endl;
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
            std::cerr << "[ERROR] RoGetActivationFactory failed. hr=0x"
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
                std::cerr << "[ERROR] CreateForWindow failed. hr=0x"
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
                std::cerr << "[ERROR] CreateForMonitor failed. hr=0x"
                           << std::hex << (unsigned)hr << std::dec << std::endl;
                return false;
            }
            break;
        }

        item = newItem;
        return item != nullptr;
    }
    catch (const winrt::hresult_error& e) {
        std::cerr << "[EXCEPTION] createCaptureItem: " << winrt::to_string(e.message()) << std::endl;
        return false;
    }
    catch (const std::exception& e) {
        std::cerr << "[EXCEPTION] createCaptureItem: " << e.what() << std::endl;
        return false;
    }
}



bool WinRTCapture::Impl::createCaptureSession() {
    try {
        // 🔁 메시지 루프 없는 백그라운드 스레드에서는 CreateFreeThreaded가 안전
        auto sz = item.Size();
        framePool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
            winrtDevice,
            wg::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
            4,
            sz
        );
        if (!framePool) return false;

        session = framePool.CreateCaptureSession(item);
        if (!session) return false;

        try { session.IsBorderRequired(false); }
        catch (winrt::hresult_error const&) { /* 권한 없을 때 테두리만 남음 */ }

        // weak_ptr 캡처 유지
        std::weak_ptr<Impl> weakSelf = shared_from_this();

        frameArrivedToken = framePool.FrameArrived([weakSelf](auto&, auto&) {
            if (auto self = weakSelf.lock()) {
                try {
                    if (!self->running.load(std::memory_order_relaxed)) return;
                    auto frame = self->framePool.TryGetNextFrame();
                    if (!frame) return;
                    auto sz = frame.ContentSize();
                    {
                        std::lock_guard<std::mutex> lk(self->sizeLock);
                        if (sz.Width != self->width_ || sz.Height != self->height_) {
                            self->width_ = sz.Width;
                            self->height_ = sz.Height;
                            self->needRecreate.store(true);
                        }
                    }
                    //self->recreateFramePoolIfNeeded(frame);
                    auto tex = self->getTextureFromFrame(frame);
                    if (!tex) return;

                    cv::Mat mat;
                    if (self->copyTextureToMat(tex.get(), mat)) {
                        std::lock_guard<std::mutex> lock(self->frameMutex);
                        self->latestFrame = std::move(mat);
                        self->hasNewFrame = true;
                        self->frameCounter.fetch_add(1, std::memory_order_relaxed);
                    }
                } catch (const winrt::hresult_error& e) {
                    std::cerr << "[FrameArrived] "
                              << winrt::to_string(e.message()) << std::endl;
                    self->running.store(false);
                }
            }
        });

        session.StartCapture();
        std::cout << "[INFO] Capture session started ("
                  << sz.Width << "x" << sz.Height << ", FreeThreaded)\n";
        return true;
    }
    catch (winrt::hresult_error const& e) {
        std::cerr << "Error in createCaptureSession: "
                  << winrt::to_string(e.message()) << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::cerr << "Error in createCaptureSession: "
                  << e.what() << std::endl;
        return false;
    }
}


bool WinRTCapture::initialize() {
    if (!impl_) impl_ = std::make_shared<Impl>();
    if (impl_->session) {
        std::cerr << "[WARN] Capture already running.\n";
        return false;
    }

    // 별도 스레드에서 캡처 수행
    impl_->running.store(true);
    captureThread_  = std::thread([this]() {
        // ⚙️ WinRT COM 초기화
        winrt::init_apartment(winrt::apartment_type::multi_threaded);

        // RAII 해제 보장
        struct ApartmentGuard {
            ~ApartmentGuard() { winrt::uninit_apartment(); }
        } guard;

        try {
            if (!impl_->selectedWindow && !impl_->selectedMonitor) {
                std::cerr << "[ERROR] No window or monitor selected.\n";
                return;
            }

            if (!impl_->createD3DDevice()) {
                std::cerr << "[ERROR] createD3DDevice() failed.\n";
                return;
            }

            if (!impl_->createWinRTDevice()) {
                std::cerr << "[ERROR] createWinRTDevice() failed.\n";
                return;
            }

            bool ok = false;
            if (impl_->selectedWindow)
                ok = impl_->createCaptureItem(CaptureTargetType::Window);
            else if (impl_->selectedMonitor)
                ok = impl_->createCaptureItem(CaptureTargetType::Monitor);

            if (!ok) {
                std::cerr << "[ERROR] Failed to create capture item.\n";
                return;
            }

            auto size = impl_->item.Size();
            impl_->width_ = size.Width;
            impl_->height_ = size.Height;

            if (impl_->width_ == 0 || impl_->height_ == 0) {
                std::cerr << "[ERROR] Invalid capture size (0x0).\n";
                return;
            }

            if (!impl_->createCaptureSession()) {
                std::cerr << "[ERROR] createCaptureSession() failed.\n";
                return;
            }

            std::cout << "[INFO] Capture thread running (id: "
                      << std::this_thread::get_id() << ")\n";

            // WinRT의 FrameArrived 이벤트는 내부 스레드풀에서 처리됨.
            // 여기서는 단순 대기 루프 유지
            auto lastFrameTime = std::chrono::steady_clock::now();
            uint64_t lastSeen = 0;
            while (impl_->running.load(std::memory_order_relaxed)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                impl_->recreateFramePoolIfNeeded();

                auto nowCnt = impl_->frameCounter.load(std::memory_order_relaxed);
                if (nowCnt != lastSeen) {
                    lastSeen = nowCnt;
                    lastFrameTime = std::chrono::steady_clock::now();
                } else {
                    auto now = std::chrono::steady_clock::now();
                    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now - lastFrameTime
                    ).count();

                    if (elapsed > 1000) {
                        impl_->needRecreate.store(true);
                        impl_->recreateFramePoolIfNeeded();
                        lastFrameTime = std::chrono::steady_clock::now();
                    }
                }
            }
        }
        catch (const winrt::hresult_error& e) {
            std::cerr << "[THREAD EXCEPTION] "
                      << winrt::to_string(e.message()) << std::endl;
        }
        catch (const std::exception& e) {
            std::cerr << "[THREAD EXCEPTION] " << e.what() << std::endl;
        }

        std::cout << "[INFO] Capture thread exited.\n";
        impl_->running.store(false);
    });
    return true;
}


void WinRTCapture::Impl::recreateFramePoolIfNeeded() {
    if (!framePool) return;
    if (this->needRecreate.exchange(false)) {
        try {
            int w, h;
            {
                std::lock_guard<std::mutex> lk(sizeLock);
                w = width_;
                h = height_;
            }
            winrt::Windows::Graphics::SizeInt32 sz{w, h};
            framePool.Recreate(
                winrtDevice,
                wg::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                2,
                sz
            );
            {
                std::lock_guard<std::mutex> sLock(stagingMutex);
                staging = nullptr;
            }
        }
        catch (winrt::hresult_error const& e) {
            std::cerr << "Failed to recreate frame pool: " << winrt::to_string(e.message()) << std::endl;
        }
    }
}

bool WinRTCapture::Impl::ensureStaging(ID3D11Texture2D* srcTex) {
    if (!d3dDevice) return false;
    D3D11_TEXTURE2D_DESC desc{};
    srcTex->GetDesc(&desc);
    {
        std::lock_guard<std::mutex> sLock(stagingMutex);
        if (staging) {
            D3D11_TEXTURE2D_DESC cur{};
            staging->GetDesc(&cur);
            if (cur.Width == desc.Width && cur.Height == desc.Height && cur.Format == desc.Format) {
                return true;
            }
            staging = nullptr;
        }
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
        std::cerr << "Error in getTextureFromFrame: " << winrt::to_string(e.message()) << std::endl;
        return nullptr;
    }
    catch (std::exception const& e) {
        std::cerr << "Error in getTextureFromFrame: " << e.what() << std::endl;
        return nullptr;
    }
}

bool WinRTCapture::Impl::copyTextureToMat(ID3D11Texture2D* srcTex, cv::Mat& mat) {
    try {
        if (!ensureStaging(srcTex)) return false;

        D3D11_TEXTURE2D_DESC desc{};
        srcTex->GetDesc(&desc);

        if (desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM)
            pixelFormat = PixelFormat::BGRA;
        else if (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM)
            pixelFormat = PixelFormat::RGBA;
        else if (desc.Format == DXGI_FORMAT_NV12)
            pixelFormat = PixelFormat::NV12;
        else
            pixelFormat = PixelFormat::Unknown;
        
        int w, h;
        {
            std::lock_guard<std::mutex> lk(sizeLock);
            w = width_;
            h = height_;
        }

        UINT copyWidth  = std::min<UINT>(w, desc.Width);
        UINT copyHeight = std::min<UINT>(h, desc.Height);

        D3D11_BOX box{};
        box.left = 0;
        box.top = 0;
        box.front = 0;
        box.right = copyWidth;
        box.bottom = copyHeight;
        box.back = 1;

        d3dContext->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, srcTex, 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(d3dContext->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            return false;
        }

        struct D3DMapGuard {
            ID3D11DeviceContext* context;
            ID3D11Resource* resource;
            ~D3DMapGuard() { context->Unmap(resource, 0); }
        } guard{ d3dContext.get(), staging.get() };

        cv::Mat bgra(copyHeight, copyWidth, CV_8UC4, mapped.pData, mapped.RowPitch);
        bgra.copyTo(mat);

        return true;
    }
    catch (winrt::hresult_error const& e) {
        std::cerr << "Error in copyTextureToMat: " << winrt::to_string(e.message()) << std::endl;
        return false;
    }
    catch (const cv::Exception& e) {
        std::cerr << "OpenCV Error in copyTextureToMat: " << e.what() << std::endl;
        return false;
    }
    catch (std::exception const& e) {
        std::cerr << "Error in copyTextureToMat: " << e.what() << std::endl;
        return false;
    }
}

void WinRTCapture::release() {
    if (!impl_) return;

    if (impl_->session || impl_->framePool) {
        stopAsync();
    }
    impl_.reset();
}

void WinRTCapture::stopAsync() {
    if (!impl_) return;

    std::cout << "[INFO] Stopping capture..." << std::endl;

    try {
        impl_->running.store(false);
        impl_->hasNewFrame = false;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // ✅ 먼저 이벤트 핸들러 제거 (토큰 유효 시)
        if (impl_->framePool) {
            impl_->framePool.FrameArrived(impl_->frameArrivedToken); // remove handler
            impl_->frameArrivedToken = {};
            impl_->framePool.Close();
            impl_->framePool = nullptr;
        }
        if (impl_->session) {
            impl_->session.Close();
            impl_->session = nullptr;
        }

        if (captureThread_.joinable()) {
            std::cout << "[INFO] Waiting for capture thread to finish..." << std::endl;
            captureThread_.join();
            std::cout << "[INFO] Capture thread joined." << std::endl;
        }

        impl_->staging = nullptr;
        impl_->item = nullptr;
        impl_->winrtDevice = nullptr;
        impl_->d3dContext = nullptr;
        impl_->d3dDevice = nullptr;

        std::cout << "[INFO] Capture stopped and resources released." << std::endl;
    }
    catch (const winrt::hresult_error& e) {
        std::cerr << "[ERROR] stopAsync() failed (hresult): "
                  << winrt::to_string(e.message()) << std::endl;
    }
    catch (const std::exception& e) {
        std::cerr << "[ERROR] stopAsync() failed: " << e.what() << std::endl;
    }
}

bool WinRTCapture::getLatestFrame(cv::Mat& outFrame) {
    if (!impl_) return false;
    std::lock_guard<std::mutex> lock(impl_->frameMutex);

    // ✅ 락 안에서 최신 여부와 비어있음 동시 체크
    if (impl_->latestFrame.empty())
        return false;

    impl_->latestFrame.copyTo(outFrame);
    impl_->hasNewFrame = false;  // 소비 완료
    return true;
}

WinRTCapture::PixelFormat WinRTCapture::getPixelFormat() const {
    return impl_ ? impl_->pixelFormat : PixelFormat::Unknown;
}


#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <locale>
#include <codecvt>

int run_winrt_capture() {
    // UTF-8 콘솔 모드 설정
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

    std::cout << "ESC를 누르면 종료됩니다.\n";

    // 최신 프레임만 유지하는 폴링 루프
    cv::Mat frame;
    while (true) {
        if (cap.getLatestFrame(frame)) {
            if (!frame.empty()) {
                cv::Mat bgrFrame;
                cv::cvtColor(frame, bgrFrame, cv::COLOR_BGRA2BGR);
                cv::imshow("WinRT Latest Frame Capture", bgrFrame);
            }
        }

        // ESC 종료
        if (cv::waitKey(1) == 27) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5)); // CPU 부담 완화
    }

    cap.stopAsync();
    cap.release();
    cv::destroyAllWindows();
    return 0;
}