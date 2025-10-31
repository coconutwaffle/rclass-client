#include "track_manager/capturer_track_source.hpp"

#include <modules/video_capture/video_capture_factory.h>
#include <rtc_base/ref_counted_object.h>

rtc::scoped_refptr<CapturerTrackSource> CapturerTrackSource::Create(int device_index) {
    std::unique_ptr<webrtc::VideoCaptureModule::DeviceInfo> info(
        webrtc::VideoCaptureFactory::CreateDeviceInfo());
    if (!info) {
        return nullptr;
    }

    char device_name[256];
    char unique_name[256];
    if (info->GetDeviceName(device_index, device_name, sizeof(device_name),
                            unique_name, sizeof(unique_name)) != 0) {
        return nullptr;
    }

    rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm =
        webrtc::VideoCaptureFactory::Create(unique_name);
    if (!vcm) {
        return nullptr;
    }

    return rtc::make_ref_counted<CapturerTrackSource>(std::move(vcm));
}

void CapturerTrackSource::AddOrUpdateSink(
    rtc::VideoSinkInterface<webrtc::VideoFrame>* sink,
    const rtc::VideoSinkWants& wants) {
    broadcaster_.AddOrUpdateSink(sink, wants);
}

void CapturerTrackSource::RemoveSink(
    rtc::VideoSinkInterface<webrtc::VideoFrame>* sink) {
    broadcaster_.RemoveSink(sink);
}

CapturerTrackSource::CapturerTrackSource(
    rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm)
    : webrtc::VideoTrackSource(/*remote=*/false), vcm_(std::move(vcm)) {
    vcm_->RegisterCaptureDataCallback(this);

    webrtc::VideoCaptureCapability capability;
    vcm_->CaptureSettings(capability);
    vcm_->StartCapture(capability);
}

CapturerTrackSource::~CapturerTrackSource() {
    if (vcm_) {
        vcm_->StopCapture();
        vcm_->DeRegisterCaptureDataCallback();
    }
}

void CapturerTrackSource::OnFrame(const webrtc::VideoFrame& frame) {
    broadcaster_.OnFrame(frame);
}

rtc::VideoSourceInterface<webrtc::VideoFrame>* CapturerTrackSource::source() {
    return this;
}
