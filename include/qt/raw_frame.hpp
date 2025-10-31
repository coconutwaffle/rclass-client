// qt/raw_frame.hpp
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
    Limited601,  ///< libyuv::I420ToRGBA (Y 16–235 가정)
    FullJPEG     ///< libyuv::J420ToRGBA (Y 0–255 가정)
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

/** 목적지 버퍼 요청 */
using RequestARGBBuffer = std::function<ARGBView(int w, int h, int64_t ts_us)>;

/** 변환 완료 알림 */
using ARGBReadyCallback = std::function<void(const ARGBView&)>;

/**
 * @brief WebRTC VideoSink: I420 → RGBA 변환 후 콜백
 * - 요청 버퍼(view)에 직접 써서 중간 복사 없음
 */
class EXPORT_API RawVideoSink final : public rtc::VideoSinkInterface<webrtc::VideoFrame> {
public:
    RawVideoSink(RequestARGBBuffer req,
                 ARGBReadyCallback on_ready,
                 Range range = Range::Limited601) noexcept;

    void OnFrame(const webrtc::VideoFrame& frame) override;

    Range range() const noexcept;
    void  setRange(Range r) noexcept;

private:
    RequestARGBBuffer    req_;
    ARGBReadyCallback    on_ready_;
    std::atomic<Range>   range_{Range::Limited601};

    // fallback scratch (요청 콜백이 없거나 실패 시)
    std::vector<uint8_t> scratch_;
    mutable std::mutex   scratch_mx_;
};

} // namespace rclass
