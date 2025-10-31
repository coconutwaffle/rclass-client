#pragma once

#include <memory>
#include <thread>
#include <atomic>

#include <opencv2/opencv.hpp>

#include <api/video/i420_buffer.h>
#include <media/base/video_broadcaster.h>
#include <pc/video_track_source.h>
#include <rtc_base/ref_counted_object.h>

#include "winrt_capture/winrt_capture.hpp"
#include "track_manager/LocalTrackManager.hpp" // For VideoTrackType enum

class WinRtTrackSource : public webrtc::VideoTrackSource {
public:
    static rtc::scoped_refptr<WinRtTrackSource> Create(
        LocalTrackManager::VideoTrackType type,
        int index);

    void AddOrUpdateSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink,
                         const rtc::VideoSinkWants& wants) override;

    void RemoveSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink) override;

protected:
    explicit WinRtTrackSource(std::unique_ptr<WinRTCapture> capturer);
    ~WinRtTrackSource() override;

private:
    void CaptureThread();
    rtc::VideoSourceInterface<webrtc::VideoFrame>* source() override;

    std::unique_ptr<WinRTCapture> capturer_;
    rtc::VideoBroadcaster broadcaster_;
    std::thread capture_thread_;
    std::atomic<bool> running_{ false };
};
