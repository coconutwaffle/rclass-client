// raw_frame.cpp
#include "qt/raw_frame.hpp"

#ifndef RCLASS_HAVE_LIBYUV
#define RCLASS_HAVE_LIBYUV 1
#endif
#if RCLASS_HAVE_LIBYUV
  #include <libyuv.h>
#endif

namespace rclass {

RawVideoSink::RawVideoSink(RequestARGBBuffer req,
                           ARGBReadyCallback on_ready,
                           Range range) noexcept
    : req_(std::move(req)), on_ready_(std::move(on_ready)), range_(range) {}

void RawVideoSink::OnFrame(const webrtc::VideoFrame& frame) {
    auto vf = frame.video_frame_buffer();
    if (!vf) return;

    rtc::scoped_refptr<webrtc::I420BufferInterface> i420 = vf->ToI420();
    if (!i420) return;

    const int w   = i420->width();
    const int h   = i420->height();
    const int64_t ts = frame.timestamp_us();

    // 목적지 버퍼 요청(우리 쪽 풀 슬롯로 직접 작성)
    ARGBView view;
    if (req_) view = req_(w, h, ts);

    
    if (!view) {
        return; // 그냥 frame drop
        // 요청 실패 시 scratch로 변환
        std::lock_guard<std::mutex> lk(scratch_mx_);
        const int need = w * 4 * h;
        if ((int)scratch_.size() < need) scratch_.resize(need);
        view = { scratch_.data(), w * 4, w, h, ts };
    }

#if RCLASS_HAVE_LIBYUV
    const Range r = range_.load(std::memory_order_acquire);
    if (r == Range::FullJPEG) {
        // Full range (JPEG)
        libyuv::J420ToARGB(
            i420->DataY(), i420->StrideY(),
            i420->DataU(), i420->StrideU(),
            i420->DataV(), i420->StrideV(),
            view.data, view.stride,
            w, h
        );
    } else {
        // Limited (BT.601)
        libyuv::I420ToARGB(
            i420->DataY(), i420->StrideY(),
            i420->DataU(), i420->StrideU(),
            i420->DataV(), i420->StrideV(),
            view.data, view.stride,
            w, h
        );
    }
#else
    // libyuv 미존재시: 그레이스케일
    for (int y = 0; y < h; ++y) {
        uint8_t* rowD = view.data + y * view.stride;
        const uint8_t* rowY = i420->DataY() + y * i420->StrideY();
        for (int x = 0; x < w; ++x) {
            const uint8_t Y = rowY[x];
            rowD[4*x+0] = Y; // R
            rowD[4*x+1] = Y; // G
            rowD[4*x+2] = Y; // B
            rowD[4*x+3] = 0xFF;
        }
    }
#endif

    if (on_ready_) on_ready_(view);
}

Range RawVideoSink::range() const noexcept {
    return range_.load(std::memory_order_acquire);
}
void RawVideoSink::setRange(Range r) noexcept {
    range_.store(r, std::memory_order_release);
}

} // namespace rclass
