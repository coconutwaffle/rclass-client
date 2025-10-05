#pragma once

#include <api/media_stream_interface.h>
#include <api/video/video_frame.h>
#include <api/video/video_source_interface.h>
#include <media/base/video_broadcaster.h>
#include <modules/video_capture/video_capture.h>
#include <pc/video_track_source.h>
#include <rtc_base/ref_counted_object.h>

class CapturerTrackSource : public webrtc::VideoTrackSource,
                            public rtc::VideoSinkInterface<webrtc::VideoFrame> {
public:
    static rtc::scoped_refptr<CapturerTrackSource> Create(int device_index);

    void AddOrUpdateSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink,
                         const rtc::VideoSinkWants& wants) override;
    void RemoveSink(rtc::VideoSinkInterface<webrtc::VideoFrame>* sink) override;

protected:
    explicit CapturerTrackSource(rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm);
    ~CapturerTrackSource() override;

    void OnFrame(const webrtc::VideoFrame& frame) override;

private:
    rtc::VideoSourceInterface<webrtc::VideoFrame>* source() override;

    rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm_;
    rtc::VideoBroadcaster broadcaster_;
};
