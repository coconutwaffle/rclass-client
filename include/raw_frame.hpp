#pragma once

#include <functional>
#include <cstdint>
#include <vector>
#include <atomic>
#include <mutex>

#include <export_api.hpp>

// WebRTC
#include <api/video/video_frame.h>
#include <api/video/video_sink_interface.h>
#include <api/video/i420_buffer.h>
#include <api/scoped_refptr.h>

namespace rclass {

/** 변환 범위 */
enum class EXPORT_API Range {
    Limited601,  ///< libyuv::I420ToARGB (Y 16–235 가정)
    FullJPEG     ///< libyuv::J420ToARGB (Y 0–255 가정)
};

/** ARGB 뷰 (포인터만 보유; 소유권 없음) */
struct EXPORT_API ARGBView {
    uint8_t* data = nullptr;
    int      stride = 0;  // bytes per line
    int      w = 0;
    int      h = 0;
    int64_t  ts_us = 0;
    explicit operator bool() const { return data && w>0 && h>0 && stride>=w*4; }
};

/** ARGB 목적지 버퍼를 요청하는 콜백 */
using RequestARGBBuffer = std::function<ARGBView(int w, int h, int64_t ts_us)>;

/** ARGB 변환 완료 알림 콜백 */
using ARGBReadyCallback = std::function<void(const ARGBView&)>;

/**
 * @brief WebRTC VideoSink: I420 → ARGB 변환 수행 후 ARGB 콜백 (스레드 세이프)
 *
 * - WebRTC의 비-UI 스레드(캡처/디코드/트랙 워커)에서 OnFrame()이 호출됩니다.
 * - 콜백(req_, on_ready_)는 호출자 측에서 스레드 세이프하게 작성되어야 합니다.
 * - 내부 scratch 버퍼는 mutex로 보호되어 다중 스레드에서도 안전합니다.
 * - range_는 atomic으로 보호합니다.
 */
class EXPORT_API RawVideoSink final : public rtc::VideoSinkInterface<webrtc::VideoFrame> {
public:
    RawVideoSink(RequestARGBBuffer req,
                 ARGBReadyCallback on_ready,
                 Range range = Range::Limited601) noexcept;

    void OnFrame(const webrtc::VideoFrame& frame) override; // noexcept 아님: WebRTC 시그니처

    Range range() const noexcept;
    void  setRange(Range r) noexcept;

private:
    void ensureScratch(int w, int h) noexcept;

    // 콜백(불변): 콜백 교체가 필요하다면 별도 set 메소드를 만들고 mutex/atomic으로 보호하세요.
    const RequestARGBBuffer req_;
    const ARGBReadyCallback on_ready_;

    // 상태
    std::atomic<Range>      range_;

    // 내부 fallback 버퍼 + 보호용 뮤텍스
    std::vector<uint8_t>    scratch_;
    mutable std::mutex      scratch_mx_;
};

} // namespace rclass
