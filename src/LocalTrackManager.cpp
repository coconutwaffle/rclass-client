// 표준 C++ / STL (없음)

// WebRTC Core
#include <api/audio_codecs/builtin_audio_encoder_factory.h>
#include <api/audio_codecs/builtin_audio_decoder_factory.h>
#include <api/video_codecs/builtin_video_encoder_factory.h>
#include <api/video_codecs/builtin_video_decoder_factory.h>
#include <modules/video_capture/video_capture_factory.h>
#include <pc/video_track_source.h>
#include <rtc_base/ref_counted_object.h>

// WebRTC Media
#include <media/base/video_broadcaster.h>

// Local
#include "LocalTrackManager.hpp"
#include "log.hpp"
#include "capturer_track_source.hpp"
#include "opencv_track_source.hpp"
#include "winrt_track_source.hpp"

#include <Windows.h>

namespace { // anonymous namespace for helper
    std::string wstring_to_string(const std::wstring& wstr) {
        if (wstr.empty()) return std::string();
        int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
        std::string strTo(size_needed, 0);
        WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
        return strTo;
    }
}

// 생성자
LocalTrackManager::LocalTrackManager(std::shared_ptr<EyesDetector> idect) : idect_(idect)
{
  network_thread = rtc::Thread::CreateWithSocketServer();
  worker_thread = rtc::Thread::Create();
  signaling_thread = rtc::Thread::Create();

  network_thread->Start();
  worker_thread->Start();
  signaling_thread->Start();

  task_queue_factory = webrtc::CreateDefaultTaskQueueFactory();
  adm = webrtc::AudioDeviceModule::Create(webrtc::AudioDeviceModule::kPlatformDefaultAudio,
                                          task_queue_factory.get());
  if (!adm) {
    LOGE("LocalTrackManager", "Failed to create AudioDeviceModule");
  } else {
    adm->Init();
  }
  factory = webrtc::CreatePeerConnectionFactory(
      network_thread.get(), worker_thread.get(), signaling_thread.get(),
      adm,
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

rtc::scoped_refptr<webrtc::AudioTrackInterface> LocalTrackManager::GetAudioTrack(int index)
{
  if (!factory || !adm) {
    LOGE("GetTrack(Audio)", "factory or adm is null");
    return nullptr;
  }
  
  // 1) index가 유효하면 해당 녹음 장치로 설정
  int16_t num_record = adm->RecordingDevices();
  if (index >= 0 && index < num_record) {
    int rv = adm->SetRecordingDevice(static_cast<uint16_t>(index));
    if (rv != 0) {
      LOGE("GetTrack(Audio)", "SetRecordingDevice(" << index <<") failed: " << rv);
    } else {
      // (선택) 초기화: 일부 환경에서 미리 InitRecording이 필요할 수 있음
      rv = adm->InitRecording();
      if (rv != 0) {
        LOGE("GetTrack(Audio)", "InitRecording() failed: " << rv);
      }
    }
  } else {
    // 인덱스가 음수/범위밖이면 시스템 기본 장치 사용 (아무것도 안 함)
    LOGI("GetTrack(Audio)", "use default recording device (index ignored)");
  }

  // 2) AudioSource/Track 생성
  cricket::AudioOptions options; // 필요시 옵션 세팅
  auto audio_source = factory->CreateAudioSource(options);
  if (!audio_source) {
    LOGE("GetTrack(Audio)", "CreateAudioSource failed");
    return nullptr;
  }

  auto audio_track = factory->CreateAudioTrack("local_audio", audio_source.get());
  if (!audio_track) {
    LOGE("GetTrack(Audio)", "CreateAudioTrack failed");
    return nullptr;
  }

  return audio_track;
}

rtc::scoped_refptr<webrtc::VideoTrackInterface> LocalTrackManager::GetVideoTrack(VideoTrackType type, int index)
{
    auto video_source = CreateVideoSource(type, index);
    if (!video_source)
    {
        LOGE("GetVideoTrack", "Failed to create video source");
        return nullptr;
    }

    std::string track_id = "local_video";
    if (type == VideoTrackType::kOpenCV) {
        track_id = "opencv_video";
    } else if (type == VideoTrackType::kMonitor) {
        track_id = "monitor_video";
    } else if (type == VideoTrackType::kWindow) {
        track_id = "window_video";
    }
    
    return factory->CreateVideoTrack(track_id, video_source.get());
}

rtc::scoped_refptr<webrtc::VideoTrackSource> LocalTrackManager::CreateVideoSource(VideoTrackType type, int index)
{
    switch (type)
    {
    case VideoTrackType::kWebRTC:
        return CapturerTrackSource::Create(index);
    case VideoTrackType::kOpenCV:
    {
        const int width = 640;
        const int height = 480;
        const int fps = 30;
        return OpenCvTrackSource::Create(index, width, height, fps, idect_);
    }
    case VideoTrackType::kMonitor:
    case VideoTrackType::kWindow:
        return WinRtTrackSource::Create(type, index);
    default:
        LOGE("CreateVideoSource", "Unknown video track type");
        return nullptr;
    }
}


std::vector<DeviceInfo> LocalTrackManager::getVideoDevices(VideoDeviceType type)
{
    std::vector<DeviceInfo> devices;

    if (type == VideoDeviceType::All || type == VideoDeviceType::OpenCV) {
        // For now, let's assume one virtual OpenCV device.
        // The ListOpenCvVideoDevices implementation was probing, which is slow.
        devices.push_back({"OpenCV Virtual Camera", 0, true});
    }

    if (type == VideoDeviceType::All || type == VideoDeviceType::WebRTC) {
        auto webrtc_devices = ListVideoDevices();
        for (size_t i = 0; i < webrtc_devices.size(); ++i) {
            devices.push_back({webrtc_devices[i], static_cast<int>(i), false});
        }
    }
    return devices;
}

std::vector<DeviceInfo> LocalTrackManager::getAudioDevices()
{
    std::vector<DeviceInfo> devices;
    auto audio_devices = ListAudioDevices();
    for (size_t i = 0; i < audio_devices.size(); ++i) {
        devices.push_back({audio_devices[i], static_cast<int>(i), false});
    }
    return devices;
}

std::vector<DeviceInfo> LocalTrackManager::getMonitors()
{
    std::vector<DeviceInfo> devices;
    WinRTCapture capture;
    std::vector<std::wstring> monitor_list;
    if (capture.getMonitorList(monitor_list)) {
        for (size_t i = 0; i < monitor_list.size(); ++i) {
            devices.push_back({wstring_to_string(monitor_list[i]), static_cast<int>(i), false});
        }
    }
    return devices;
}

std::vector<DeviceInfo> LocalTrackManager::getWindows()
{
    std::vector<DeviceInfo> devices;
    WinRTCapture capture;
    std::vector<std::wstring> window_list;
    if (capture.getWindowList(window_list)) {
        for (size_t i = 0; i < window_list.size(); ++i) {
            // Let's filter out empty window titles
            if (!window_list[i].empty()) {
                devices.push_back({wstring_to_string(window_list[i]), static_cast<int>(i), false});
            }
        }
    }
    return devices;
}

// -------------------- 오디오 --------------------
std::vector<std::string> LocalTrackManager::ListAudioDevices()
{
  std::vector<std::string> devices;
  if (!adm) return devices;

  int16_t num_record = adm->RecordingDevices();
  for (int i = 0; i < num_record; ++i) {
    char name[webrtc::kAdmMaxDeviceNameSize] = {};
    char guid[webrtc::kAdmMaxGuidSize] = {};
    if (adm->RecordingDeviceName(i, name, guid) == 0) {
      devices.push_back(std::string(name) + " (" + std::string(guid) + ")");
    }
  }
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
    char name[webrtc::kAdmMaxDeviceNameSize];
    char unique_name[webrtc::kAdmMaxGuidSize];
    if (device_info->GetDeviceName(i, name, sizeof(name), unique_name, sizeof(unique_name)) == 0)
    {
      devices.push_back(std::string(name) + " (" + unique_name + ")");
    }
  }

  return devices;
}

std::vector<std::string> LocalTrackManager::ListOpenCvVideoDevices()
{
    std::vector<std::string> devices;
    for (int i = 0; i < 10; ++i) {
        cv::VideoCapture cap(i);
        if (cap.isOpened()) {
            devices.push_back("OpenCV Camera #" + std::to_string(i));
            cap.release();
        } else {
            break;
        }
    }
    return devices;
}

LocalTrackManager::~LocalTrackManager()
{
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
  factory = nullptr;
}
