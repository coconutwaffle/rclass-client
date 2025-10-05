#pragma once

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <export_api.hpp>
#include <d3d11_4.h>
#include <winrt/base.h>

namespace cv {
    class Mat;
}

/**
 * @class WinRTCapture
 * @brief Windows Graphics Capture (WinRT API 기반) 캡처 래퍼 클래스
 *
 * WinRTCapture는 Windows 10 이상의 GraphicsCapture API를 사용하여
 * - 창(Window) 단위 캡처
 * - 모니터(Screen) 단위 캡처
 * 기능을 제공합니다.
 *
 * Direct3D11 기반의 GPU 캡처 파이프라인을 사용하며,
 * 프레임 콜백을 통해 OpenCV `cv::Mat` 또는 `ID3D11Texture2D` 객체로 프레임을 전달합니다.
 *
 * 주요 사용 단계:
 * 1. `getWindowList()` 또는 `getMonitorList()` 로 대상 목록을 조회
 * 2. `selectWindow()` 또는 `selectMonitor()` 로 캡처 대상 선택
 * 3. `initialize()` 로 캡처 파이프라인 초기화
 * 4. `setOnFrame()` 으로 프레임 콜백 등록
 * 5. `stopAsync()` / `release()` 로 종료
 */
class WinRTCapture {
public:
    /**
     * @brief 기본 생성자. 내부 리소스를 초기화합니다.
     */
    WinRTCapture();

    /**
     * @brief 소멸자. 모든 캡처 리소스를 해제합니다.
     */
    ~WinRTCapture();

    /// 복사 금지 (리소스 중복 방지)
    WinRTCapture(const WinRTCapture&) = delete;
    WinRTCapture& operator=(const WinRTCapture&) = delete;

    /// 이동 생성 및 이동 대입 허용
    WinRTCapture(WinRTCapture&&) noexcept;
    WinRTCapture& operator=(WinRTCapture&&) noexcept;

    /**
     * @brief 현재 실행 중인 창(윈도우) 목록을 가져옵니다.
     * @param[out] outList 캡처 가능한 창의 제목 목록이 저장됩니다.
     * @return 성공 시 true, 실패 시 false
     */
    bool getWindowList(std::vector<std::wstring>& outList);

    /**
     * @brief 캡처할 창을 인덱스로 선택합니다.
     * @param index `getWindowList()`에서 반환된 목록의 인덱스
     * @return 선택 성공 시 true, 실패 시 false
     */
    bool selectWindow(int index);
    
    /**
     * @brief 현재 연결된 모니터(디스플레이) 목록을 가져옵니다.
     * @param[out] outList 모니터 식별자 문자열 목록 (예: "\\\\.\\DISPLAY1")
     * @return 성공 시 true, 실패 시 false
     */
    bool getMonitorList(std::vector<std::wstring>& outList);

    /**
     * @brief 캡처할 모니터를 인덱스로 선택합니다.
     * @param index `getMonitorList()`에서 반환된 목록의 인덱스
     * @return 선택 성공 시 true, 실패 시 false
     */
    bool selectMonitor(int index);

    /**
     * @brief 캡처 세션을 초기화합니다.
     *
     * D3D11 디바이스 및 WinRT GraphicsCaptureItem 등을 초기화하며,
     * `selectWindow()` 또는 `selectMonitor()` 호출 후 반드시 실행되어야 합니다.
     *
     * @return 초기화 성공 시 true, 실패 시 false
     */
    bool initialize();

    /**
     * @brief OpenCV Mat 프레임 콜백 설정
     *
     * 각 프레임이 CPU로 복사된 후 `cv::Mat` 형태로 전달됩니다.
     * 실시간 처리가 필요한 경우 성능 부담이 있을 수 있습니다.
     *
     * @param callback `void(const cv::Mat&)` 형태의 콜백 함수
     */
    void setOnFrame(std::function<void(const cv::Mat&)> callback);

    /**
     * @brief Direct3D11 Texture2D 프레임 콜백 설정
     *
     * GPU 상의 `ID3D11Texture2D` 객체를 그대로 전달받습니다.
     * 고성능 GPU 파이프라인 연결 시 유용합니다.
     *
     * @param callback `void(winrt::com_ptr<ID3D11Texture2D>)` 형태의 콜백 함수
     */
    void setOnFrame(std::function<void(winrt::com_ptr<ID3D11Texture2D>)> callback);

    /**
     * @brief 비동기 캡처를 중단합니다.
     *
     * 내부적으로 실행 중인 Frame Pool / Capture Session 스레드를 종료합니다.
     * 완전한 해제를 원할 경우 `release()`를 호출하세요.
     */
    void stopAsync();

    /**
     * @brief 모든 리소스를 해제합니다.
     *
     * 캡처 세션, Direct3D 디바이스, COM 오브젝트 등을 모두 해제합니다.
     * 재사용할 경우 새로 `initialize()` 해야 합니다.
     */
    void release();

private:
    /// 내부 구현 (Pimpl idiom)
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * @brief 간단한 WinRT 캡처 데모 실행 함수
 *
 * 콘솔 인터페이스로 창/모니터를 선택하고,
 * OpenCV 창을 통해 실시간으로 캡처 화면을 표시합니다.
 *
 * @return 종료 코드 (성공 시 0, 실패 시 1)
 */
int run_winrt_capture();
