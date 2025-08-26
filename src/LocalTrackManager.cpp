#include "LocalTrackManager.hpp"
#include "modules/video_capture/video_capture_factory.h"
#include "pc/video_track_source.h"
#include "rtc_base/ref_counted_object.h"
#include "media/base/video_broadcaster.h"
#include "api/audio_codecs/builtin_audio_encoder_factory.h"
#include "api/audio_codecs/builtin_audio_decoder_factory.h"
#include "api/video_codecs/builtin_video_encoder_factory.h"
#include "api/video_codecs/builtin_video_decoder_factory.h"

#include "log.hpp"
class CapturerTrackSource : public webrtc::VideoTrackSource,
                            public rtc::VideoSinkInterface<webrtc::VideoFrame>
{
public:
  static rtc::scoped_refptr<CapturerTrackSource> Create(int device_index)
  {
    std::unique_ptr<webrtc::VideoCaptureModule::DeviceInfo> info(
        webrtc::VideoCaptureFactory::CreateDeviceInfo());
    if (!info)
    {
      return nullptr;
    }

    char device_name[256];
    char unique_name[256];
    if (info->GetDeviceName(device_index, device_name, sizeof(device_name),
                            unique_name, sizeof(unique_name)) != 0)
    {
      return nullptr;
    }

    rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm =
        webrtc::VideoCaptureFactory::Create(unique_name);
    if (!vcm)
    {
      return nullptr;
    }

    return rtc::make_ref_counted<CapturerTrackSource>(std::move(vcm));
  }

  // rtc::VideoSourceInterface<webrtc::VideoFrame> implementation
  void AddOrUpdateSink(rtc::VideoSinkInterface<webrtc::VideoFrame> *sink,
                       const rtc::VideoSinkWants &wants) override
  {
    broadcaster_.AddOrUpdateSink(sink, wants);
  }

  void RemoveSink(rtc::VideoSinkInterface<webrtc::VideoFrame> *sink) override
  {
    broadcaster_.RemoveSink(sink);
  }

protected:
  explicit CapturerTrackSource(
      rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm)
      : webrtc::VideoTrackSource(/*remote=*/false), vcm_(std::move(vcm))
  {
    vcm_->RegisterCaptureDataCallback(this);

    webrtc::VideoCaptureCapability capability;
    vcm_->CaptureSettings(capability);
    vcm_->StartCapture(capability);
  }

  ~CapturerTrackSource() override
  {
    if (vcm_)
    {
      vcm_->StopCapture();
      vcm_->DeRegisterCaptureDataCallback();
    }
  }

  // rtc::VideoSinkInterface<webrtc::VideoFrame> implementation
  void OnFrame(const webrtc::VideoFrame &frame) override
  {
    broadcaster_.OnFrame(frame);
  }

private:
  rtc::VideoSourceInterface<webrtc::VideoFrame> *source() override
  {
    return this;
  }
  rtc::scoped_refptr<webrtc::VideoCaptureModule> vcm_;
  rtc::VideoBroadcaster broadcaster_;
};

// 생성자
LocalTrackManager::LocalTrackManager()
{
  network_thread = rtc::Thread::CreateWithSocketServer();
  worker_thread = rtc::Thread::Create();
  signaling_thread = rtc::Thread::Create();
  network_thread->Start();
  worker_thread->Start();
  signaling_thread->Start();
  factory = webrtc::CreatePeerConnectionFactory(
      network_thread.get(), worker_thread.get(), signaling_thread.get(),
      nullptr /* default_adm */,
      webrtc::CreateBuiltinAudioEncoderFactory(),
      webrtc::CreateBuiltinAudioDecoderFactory(),
      webrtc::CreateBuiltinVideoEncoderFactory(),
      webrtc::CreateBuiltinVideoDecoderFactory(),
      nullptr /* audio_mixer */,
      nullptr /* audio_processing */);
  if (!factory)
  {
    LOGE("LocalTrackManager", "Failed to create PeerConnectionFactory");
  }
}

rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> LocalTrackManager::GetTrack(TrackType t, int index)
{
  if (t == TrackType::Audio)
  {
    LOGI("GetTrack", "index unsuned");
    cricket::AudioOptions options;
    auto audio_source = factory->CreateAudioSource(options);
    auto audio_track = factory->CreateAudioTrack("local_audio", audio_source.get());
    return audio_track;
  }
  else if(t == TrackType::Video) 
  {
    rtc::scoped_refptr<CapturerTrackSource> video_source =
        CapturerTrackSource::Create(index);

    if (!video_source)
    {
      return false;
    }

    auto video_track = factory->CreateVideoTrack("local_video", video_source.get());
    return video_track;
  }
  return nullptr;
}

std::vector<std::string> LocalTrackManager::ListDevices(TrackType t)
{
    if (t == TrackType::Audio)
        return ListAudioDevices();
    else if (t == TrackType::Video)
        return ListVideoDevices();
    else {
        LOGE("ListDevices", "Not supported");
        return {};
    }
}

// -------------------- 오디오 --------------------
std::vector<std::string> LocalTrackManager::ListAudioDevices()
{
    std::vector<std::string> devices;

    // WebRTC C++에서는 기본 ADM으로만 동작하는 경우가 많음
    devices.push_back("Default Microphone (ADM managed)");
    return devices;
}

// -------------------- 비디오 --------------------
std::vector<std::string> LocalTrackManager::ListVideoDevices()
{
    std::vector<std::string> devices;

    std::unique_ptr<webrtc::VideoCaptureModule::DeviceInfo> device_info(
        webrtc::VideoCaptureFactory::CreateDeviceInfo());

    if (!device_info)
        return devices;

    int num_devices = device_info->NumberOfDevices();
    for (int i = 0; i < num_devices; i++)
    {
        char name[256];
        char unique_name[256];
        if (device_info->GetDeviceName(i, name, sizeof(name), unique_name, sizeof(unique_name)) == 0) {
            devices.push_back(std::string(name) + " (" + unique_name + ")");
        }
    }

    return devices;
}


LocalTrackManager::~LocalTrackManager()
{
    factory = nullptr;

    // Stop threads in reverse order (signaling → worker → network)
    if (signaling_thread)
    {
        signaling_thread->Stop();
        signaling_thread.reset();
    }

    if (worker_thread)
    {
        worker_thread->Stop();
        worker_thread.reset();
    }

    if (network_thread)
    {
        network_thread->Stop();
        network_thread.reset();
    }
}