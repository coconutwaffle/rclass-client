// 표준 C++ / STL (없음)

// WebRTC Core
#include <api/audio_codecs/builtin_audio_encoder_factory.h>
#include <api/audio_codecs/builtin_audio_decoder_factory.h>
#include <api/video_codecs/builtin_video_encoder_factory.h>
#include <api/video_codecs/builtin_video_decoder_factory.h>
#include <modules/video_capture/video_capture_factory.h>
#include <pc/video_track_source.h>
#include <rtc_base/ref_counted_object.h>

#include "api/create_peerconnection_factory.h"
#include "modules/audio_device/include/audio_device.h"
#include "rtc_base/thread.h"
#include "rtc_base/logging.h"

// WebRTC Media
#include <media/base/video_broadcaster.h>

// Local
#include "LocalTrackManager.hpp"
#include "log.hpp"
#include "capturer_track_source.hpp"
#include "opencv_track_source.hpp"
#include "winrt_track_source.hpp"
#include "OpenCvCameraList.hpp"
#include "NoSpeakerADM.hpp"
#include <Windows.h>

namespace { // anonymous namespace for helper
    std::string wstring_to_string(const std::wstring& wstr) {
        if (wstr.empty()) return std::string();
        int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
        std::string strTo(size_needed, 0);
        WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
        return strTo;
    }
    LocalTrackManager* g_instance = nullptr;
}
LocalTrackManager& LocalTrackManager::Instance(std::shared_ptr<EyesDetector> idect) {
    if (!g_instance)
    {
      LOGI("LocalTrackManager", "::Instance called");
        g_instance = new LocalTrackManager(idect);
    }
    return *g_instance;
}

void LocalTrackManager::DestroyInstance() {
    if (g_instance) {
        delete g_instance;
        g_instance = nullptr;
        LOGI("LocalTrackManager", "Instance destroyed successfully");
    } else {
        LOGE("LocalTrackManager", "DestroyInstance() called but instance was already null");
    }
}

// 생성자
LocalTrackManager::LocalTrackManager(std::shared_ptr<EyesDetector> idect)
    : idect_(std::move(idect)) {
  LOGI("LocalTrackManager", "Created instance at " << this);

  network_thread   = rtc::Thread::CreateWithSocketServer();
  worker_thread    = rtc::Thread::Create();
  signaling_thread = rtc::Thread::Create();

  network_thread->SetName("webrtc_network", nullptr);
  worker_thread->SetName("webrtc_worker", nullptr);
  signaling_thread->SetName("webrtc_signaling", nullptr);

  network_thread->Start();
  worker_thread->Start();
  signaling_thread->Start();

  task_queue_factory = webrtc::CreateDefaultTaskQueueFactory();

  // 1) ADM: worker thread에서 동기 생성/초기화
  worker_thread->BlockingCall([this] {
    rtc::scoped_refptr<webrtc::AudioDeviceModule> base =
        webrtc::AudioDeviceModule::Create(
            webrtc::AudioDeviceModule::kPlatformDefaultAudio,
            task_queue_factory.get());
    if (!base) {
      LOGE("ADM", "AudioDeviceModule::Create() returned nullptr");
      return;
    }
    if (base->Init() != 0) {
      LOGE("ADM", "Failed to init AudioDeviceModule");
      return;
    }
    bool stereo_avail = false;
    if (base->StereoRecordingIsAvailable(&stereo_avail) == 0 && stereo_avail) {
      base->SetStereoRecording(true);
    }

    // 스피커 필요 없으면 래핑, 실패 시 base 사용
    adm = webrtc::CreateNoSpeakerADM(base);
    if (!adm) adm = base;
  });

  if (!adm) {
    LOGE("LocalTrackManager", "ADM is null after init");
    return;
  }

  // 2) PeerConnectionFactory: signaling thread에서 동기 생성
  signaling_thread->BlockingCall([this] {
    factory = webrtc::CreatePeerConnectionFactory(
        network_thread.get(),
        worker_thread.get(),
        signaling_thread.get(),
        adm,
        webrtc::CreateBuiltinAudioEncoderFactory(),
        webrtc::CreateBuiltinAudioDecoderFactory(),
        webrtc::CreateBuiltinVideoEncoderFactory(),
        webrtc::CreateBuiltinVideoDecoderFactory(),
        /*audio_mixer=*/nullptr,
        /*audio_processing=*/nullptr);

    if (!factory) {
      LOGE("LocalTrackManager", "Failed to create PeerConnectionFactory");
    }
  });

  if (!factory) {
    LOGE("LocalTrackManager", "PeerConnectionFactory is null after init");
  } else {
    LOGI("LocalTrackManager", "PeerConnectionFactory created successfully");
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
std::vector<DeviceInfo> LocalTrackManager::ListWebRtcVideoDevices()
{
  std::vector<DeviceInfo> devices;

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
      std::string label = std::string(name) + " (" + std::string(unique_name) + ")";
      devices.push_back({ label, i, false });
    }
  }

  return devices;
}

std::vector<DeviceInfo> LocalTrackManager::ListOpenCvVideoDevices() {
    std::vector<DeviceInfo> devices;
    auto cams = OpenCvCameraList::Enumerate();

    for (auto& cam : cams)
        devices.push_back({ cam.name, cam.index, true });

    return devices;
}


LocalTrackManager::~LocalTrackManager() {
  LOGI("LocalTrackManager", "Destroying instance " << this);

  // 1. worker에서 adm만 null로
  if (worker_thread) {
    worker_thread->BlockingCall([this] {
      if (adm) {
        LOGI("LocalTrackManager", "Releasing ADM safely (no Terminate)");
        adm = nullptr;
      }
    });
  }

  // 2. signaling에서 factory 해제 (제일 마지막)
  if (signaling_thread) {
    signaling_thread->BlockingCall([this] {
      factory = nullptr;
    });
  }

  task_queue_factory = nullptr;

  if (signaling_thread) { signaling_thread->Stop(); signaling_thread.reset(); }
  if (worker_thread)    { worker_thread->Stop();    worker_thread.reset(); }
  if (network_thread)   { network_thread->Stop();   network_thread.reset(); }

  LOGI("LocalTrackManager", "Destroyed successfully");
}
