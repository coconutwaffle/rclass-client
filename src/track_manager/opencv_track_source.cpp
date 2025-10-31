#include "track_manager/opencv_track_source.hpp"

#include "libyuv/convert.h"
#include "rtc_base/timestamp_aligner.h"

#include "log.hpp"
#include "track_manager/OpenCvCameraList.hpp"

rtc::scoped_refptr<OpenCvTrackSource> OpenCvTrackSource::Create(
    int device_index, int width, int height, int fps,
    std::shared_ptr<EyesDetector> idect) {
    auto cap = OpenCvCameraList::Open(device_index);
    if (!cap->isOpened()) {
        LOGE("OpenCvTrackSource",
             "Failed to open camera with index: " << device_index);
        return nullptr;
    }
    cap->set(cv::CAP_PROP_FRAME_WIDTH, width);
    cap->set(cv::CAP_PROP_FRAME_HEIGHT, height);
    cap->set(cv::CAP_PROP_FPS, fps);

    return rtc::make_ref_counted<OpenCvTrackSource>(std::move(cap), width, height,
                                                    fps, idect);
}

void OpenCvTrackSource::AddOrUpdateSink(
    rtc::VideoSinkInterface<webrtc::VideoFrame>* sink,
    const rtc::VideoSinkWants& wants) {
    broadcaster_.AddOrUpdateSink(sink, wants);
}

void OpenCvTrackSource::RemoveSink(
    rtc::VideoSinkInterface<webrtc::VideoFrame>* sink) {
    broadcaster_.RemoveSink(sink);
}

OpenCvTrackSource::OpenCvTrackSource(std::unique_ptr<cv::VideoCapture> cap,
                                     int width, int height, int fps,
                                     std::shared_ptr<EyesDetector> idect)
    : webrtc::VideoTrackSource(/*remote=*/false),
      cap_(std::move(cap)),
      width_(width),
      height_(height),
      fps_(fps),
      running_(true),
      buffer_pool_(/*zero_initialize=*/false, /*max_number_of_buffers=*/16),
      idect_(idect) {
    capture_thread_ = std::thread(&OpenCvTrackSource::CaptureThread, this);
    LOGI("OpenCvTrackSource", "Capture thread started for camera");
}

OpenCvTrackSource::~OpenCvTrackSource() {
    running_ = false;
    if (capture_thread_.joinable()) {
        capture_thread_.join();
    }
    LOGI("OpenCvTrackSource", "Capture thread stopped");
}

void OpenCvTrackSource::CaptureThread() {
    cv::Mat frame;
    while (running_) {
        if (!cap_->read(frame) || frame.empty()) {
            LOGE("OpenCvTrackSource", "Failed to read frame from camera");
            continue;
        }
        if (idect_) {
            idect_->onframe(frame);
        }
        if (!frame.isContinuous()) frame = frame.clone();

        if (frame.cols != width_ || frame.rows != height_) {
            cv::resize(frame, frame, cv::Size(width_, height_));
        }

        auto i420 = buffer_pool_.CreateI420Buffer(width_, height_);
        int r = libyuv::RGB24ToI420(
            frame.data, static_cast<int>(frame.step), i420->MutableDataY(),
            i420->StrideY(), i420->MutableDataU(), i420->StrideU(),
            i420->MutableDataV(), i420->StrideV(), frame.cols, frame.rows);
        if (r) {
            LOGE("OpenCvTrackSource", "RGB24ToI420 failed: " << r);
            continue;
        }

        int64_t ts_us = rtc::TimeMicros();
        
        webrtc::VideoFrame vf = webrtc::VideoFrame::Builder()
                                    .set_video_frame_buffer(i420)
                                    .set_rotation(webrtc::kVideoRotation_0)
                                    .set_timestamp_us(ts_us)
                                    .build();

        broadcaster_.OnFrame(vf);
    }
}

rtc::VideoSourceInterface<webrtc::VideoFrame>* OpenCvTrackSource::source() {
    return this;
}
