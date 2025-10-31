#pragma once

#include <atomic>
#include <memory>
#include <thread>

#include <opencv2/opencv.hpp>

#include <api/video/i420_buffer.h>
#include <common_video/include/video_frame_buffer_pool.h>
#include <media/base/video_broadcaster.h>
#include <pc/video_track_source.h>
#include <rtc_base/ref_counted_object.h>

#include "eye_detector/detect_eyes.hpp"

class OpenCvTrackSource : public webrtc::VideoTrackSource {
public:
    static rtc::scoped_refptr<OpenCvTrackSource> Create(
        int device_index, int width, int height, int fps,
        std::shared_ptr<EyesDetector> idect);

    void AddOrUpdateSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink,
                         const rtc::VideoSinkWants& wants) override;
    void RemoveSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink) override;

protected:
    explicit OpenCvTrackSource(std::unique_ptr<cv::VideoCapture> cap, int width,
                               int height, int fps,
                               std::shared_ptr<EyesDetector> idect);
    ~OpenCvTrackSource() override;

private:
    void CaptureThread();
    rtc::VideoSourceInterface<webrtc::VideoFrame>* source() override;

    std::unique_ptr<cv::VideoCapture> cap_;
    const int width_;
    const int height_;
    const int fps_;
    std::atomic<bool> running_;
    std::thread capture_thread_;
    rtc::VideoBroadcaster broadcaster_;
    webrtc::VideoFrameBufferPool buffer_pool_;
    std::shared_ptr<EyesDetector> idect_;
};
