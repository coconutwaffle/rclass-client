#include "winrt_track_source.hpp"
#include <rtc_base/logging.h>
#include <api/video/i420_buffer.h>
#include <libyuv/convert.h>
#include "log.hpp"

rtc::scoped_refptr<WinRtTrackSource> WinRtTrackSource::Create(
    LocalTrackManager::VideoTrackType type,
    int index)
{
    auto capturer = std::make_unique<WinRTCapture>();
    bool success = false;

    if (type == LocalTrackManager::VideoTrackType::kMonitor) {
        std::vector<std::wstring> monitors;
        if (capturer->getMonitorList(monitors) && index < monitors.size()) {
            success = capturer->selectMonitor(index);
        }
    } 
    else if (type == LocalTrackManager::VideoTrackType::kWindow) {
        std::vector<std::wstring> windows;
        if (capturer->getWindowList(windows) && index < windows.size()) {
            success = capturer->selectWindow(index);
        }
    }

    if (!success) {
        LOGE("WinRtTrackSource::Create", "Failed to select capture target");
        return nullptr;
    }

    if (!capturer->initialize()) {
        LOGE("WinRtTrackSource::Create", "Failed to initialize capturer");
        return nullptr;
    }

    // ✅ 올바른 방식 (명시적 scoped_refptr 생성)
    return rtc::scoped_refptr<WinRtTrackSource>(
        new rtc::RefCountedObject<WinRtTrackSource>(std::move(capturer))
    );
}


WinRtTrackSource::WinRtTrackSource(std::unique_ptr<WinRTCapture> capturer)
    : webrtc::VideoTrackSource(false), capturer_(std::move(capturer)), running_(true)
{
    capture_thread_ = std::thread(&WinRtTrackSource::CaptureThread, this);
    LOGI("WinRtTrackSource", "Consumer capture thread started");
}

WinRtTrackSource::~WinRtTrackSource() {
    running_ = false;
    if (capture_thread_.joinable()) capture_thread_.join();
    if (capturer_) {
        capturer_->stopAsync();
        capturer_->release();
    }
    LOGI("WinRtTrackSource", "Consumer thread stopped and capture released");
}

void WinRtTrackSource::AddOrUpdateSink(
    rtc::VideoSinkInterface<webrtc::VideoFrame>* sink,
    const rtc::VideoSinkWants& wants)
{
    broadcaster_.AddOrUpdateSink(sink, wants);
}

void WinRtTrackSource::RemoveSink(
    rtc::VideoSinkInterface<webrtc::VideoFrame>* sink)
{
    broadcaster_.RemoveSink(sink);
}

rtc::VideoSourceInterface<webrtc::VideoFrame>* WinRtTrackSource::source() {
    return &broadcaster_;
}

void WinRtTrackSource::CaptureThread() {
    cv::Mat frame;

#ifdef _DEBUG
    cv::namedWindow("WinRT Local Preview", cv::WINDOW_AUTOSIZE);
#endif

    while (running_) {
        if (!capturer_ || !capturer_->getLatestFrame(frame) || frame.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        int width = frame.cols;
        int height = frame.rows;

        auto fmt = capturer_->getPixelFormat();

        rtc::scoped_refptr<webrtc::I420Buffer> i420 =
            webrtc::I420Buffer::Create(width, height);

        // ✅ 포맷별 변환
        switch (fmt) {
            case WinRTCapture::PixelFormat::BGRA:
                libyuv::ARGBToI420(
                    frame.data, frame.step[0],
                    i420->MutableDataY(), i420->StrideY(),
                    i420->MutableDataU(), i420->StrideU(),
                    i420->MutableDataV(), i420->StrideV(),
                    width, height);
                break;

            case WinRTCapture::PixelFormat::RGBA:
                libyuv::ABGRToI420(
                    frame.data, frame.step[0],
                    i420->MutableDataY(), i420->StrideY(),
                    i420->MutableDataU(), i420->StrideU(),
                    i420->MutableDataV(), i420->StrideV(),
                    width, height);
                break;

            case WinRTCapture::PixelFormat::NV12:
                libyuv::NV12ToI420(
                    frame.data, frame.step[0],
                    frame.data + frame.step[0] * height, frame.step[0],
                    i420->MutableDataY(), i420->StrideY(),
                    i420->MutableDataU(), i420->StrideU(),
                    i420->MutableDataV(), i420->StrideV(),
                    width, height);
                break;

            default:
                libyuv::ARGBToI420(
                    frame.data, frame.step[0],
                    i420->MutableDataY(), i420->StrideY(),
                    i420->MutableDataU(), i420->StrideU(),
                    i420->MutableDataV(), i420->StrideV(),
                    width, height);
                break;
        }

        // ✅ WebRTC로 전송
        webrtc::VideoFrame video_frame = webrtc::VideoFrame::Builder()
            .set_video_frame_buffer(i420)
            .set_rotation(webrtc::kVideoRotation_0)
            .set_timestamp_us(rtc::TimeMicros())
            .build();

        broadcaster_.OnFrame(video_frame);

#ifdef _DEBUG
        // 💡 디버그 모드에서만 미리보기 및 로그 출력
        static WinRTCapture::PixelFormat lastFmt = WinRTCapture::PixelFormat::Unknown;
        if (fmt != lastFmt) {
            LOGI("WinRtTrackSource", "Pixel format changed: %d" << static_cast<int>(fmt));
            lastFmt = fmt;
        }

        cv::Mat bgr;
        if (fmt == WinRTCapture::PixelFormat::NV12)
            cv::cvtColor(frame, bgr, cv::COLOR_YUV2BGR_NV12);
        else
            cv::cvtColor(frame, bgr, cv::COLOR_BGRA2BGR);

        cv::imshow("WinRT Local Preview", bgr);

        if (cv::waitKey(1) == 27) {
            running_ = false;
            break;
        }
#endif
    }

#ifdef _DEBUG
    cv::destroyWindow("WinRT Local Preview");
#endif
}
