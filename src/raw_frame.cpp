// raw_frame.cpp
#include "raw_frame.hpp"
#include <mutex>

// libyuv 사용 여부: 빌드에서 정의 안 했다면 기본 사용(1)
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
    : req_(std::move(req))
    , on_ready_(std::move(on_ready))
    , range_(range)
{
}

void RawVideoSink::OnFrame(const webrtc::VideoFrame& frame) {
    // 1) 입력 유효성
    auto vf = frame.video_frame_buffer();
    if (!vf) return;

    // 2) I420로 확보 (WebRTC가 내부적으로 변환해줍니다)
    rtc::scoped_refptr<webrtc::I420BufferInterface> i420 = vf->ToI420();
    if (!i420) return;

    const int w   = i420->width();
    const int h   = i420->height();
    const int64_t ts = frame.timestamp_us();

    // 3) 목적지 버퍼 요청 (zero-copy 후보)
    ARGBView view;
    if (req_) {
        // 호출자 콜백은 자체 스레드 세이프해야 합니다.
        view = req_(w, h, ts);
    }

    // 4) Fallback: 내부 scratch 버퍼 사용 (스레드 세이프)
    if (!view) {
        std::lock_guard<std::mutex> lk(scratch_mx_);
        const int need = w * 4 * h;
        if (static_cast<int>(scratch_.size()) < need) {
            scratch_.resize(need);
        }
        view = { scratch_.data(), w * 4, w, h, ts };
    }

    // 5) 변환
#if RCLASS_HAVE_LIBYUV
    const Range r = range_.load(std::memory_order_acquire);
    if (r == Range::FullJPEG) {
        // Full range 변환
        libyuv::J420ToARGB(
            i420->DataY(), i420->StrideY(),
            i420->DataU(), i420->StrideU(),
            i420->DataV(), i420->StrideV(),
            view.data, view.stride,
            w, h
        );
    } else {
        // Limited 601 변환
        libyuv::I420ToARGB(
            i420->DataY(), i420->StrideY(),
            i420->DataU(), i420->StrideU(),
            i420->DataV(), i420->StrideV(),
            view.data, view.stride,
            w, h
        );
    }
#else
    // libyuv 미존재: 그레이스케일 채움(디버그용)
    for (int y = 0; y < h; ++y) {
        uint8_t* rowD = view.data + y * view.stride;
        const uint8_t* rowY = i420->DataY() + y * i420->StrideY();
        for (int x = 0; x < w; ++x) {
            const uint8_t Y = rowY[x];
            rowD[4*x+0] = Y; // B
            rowD[4*x+1] = Y; // G
            rowD[4*x+2] = Y; // R
            rowD[4*x+3] = 0xFF;
        }
    }
#endif

    // 6) 준비 완료 알림
    if (on_ready_) {
        // 호출자 콜백은 자체 스레드 세이프해야 합니다.
        on_ready_(view);
    }
}

Range RawVideoSink::range() const noexcept {
    return range_.load(std::memory_order_acquire);
}

void RawVideoSink::setRange(Range r) noexcept {
    range_.store(r, std::memory_order_release);
}

void RawVideoSink::ensureScratch(int w, int h) noexcept {
    // (현재 미사용: OnFrame 내부에서 직접 보호함)
    std::lock_guard<std::mutex> lk(scratch_mx_);
    const int need = w * 4 * h;
    if (static_cast<int>(scratch_.size()) < need) {
        scratch_.resize(need);
    }
}

} // namespace rclass
