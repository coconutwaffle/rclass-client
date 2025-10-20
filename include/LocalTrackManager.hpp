#pragma once

// WebRTC Core
#include <api/peer_connection_interface.h>
#include <api/create_peerconnection_factory.h>
#include <modules/audio_device/include/audio_device.h>
#include <api/task_queue/default_task_queue_factory.h>

// STL
#include <string>
#include <vector>
#include <memory>

// Local / Export
#include <export_api.hpp>
#include <opencv2/opencv.hpp>
#include <detect_eyes.hpp>
#include <winrt_capture.hpp>

// Forward declaration
namespace webrtc {
    class VideoTrackSource;
}

struct DeviceInfo {
    std::string name;
    int index;
    bool isOpencv;
};

class EXPORT_API LocalTrackManager {
public:
    enum class VideoTrackType {
        kWebRTC,
        kOpenCV,
        kMonitor,
        kWindow,
    };

    static LocalTrackManager& Instance(std::shared_ptr<EyesDetector> idect = nullptr);
    static void DestroyInstance();

    rtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> GetFactory() const { return factory; }
    rtc::scoped_refptr<webrtc::AudioDeviceModule> GetAdm() const { return adm; }

    // Device lists
    std::vector<DeviceInfo> ListOpenCvVideoDevices();
    std::vector<DeviceInfo> ListWebRtcVideoDevices();
    std::vector<DeviceInfo> getAudioDevices();
    std::vector<DeviceInfo> getMonitors();
    std::vector<DeviceInfo> getWindows();

    // Track creation
    rtc::scoped_refptr<webrtc::AudioTrackInterface> GetAudioTrack(int index);
    rtc::scoped_refptr<webrtc::VideoTrackInterface> GetVideoTrack(VideoTrackType type, int index);

private:
    LocalTrackManager(std::shared_ptr<EyesDetector> idect);
    LocalTrackManager(const LocalTrackManager&) = delete;
    ~LocalTrackManager();
    LocalTrackManager& operator=(const LocalTrackManager&) = delete;

    rtc::scoped_refptr<webrtc::VideoTrackSource> CreateVideoSource(VideoTrackType type, int index);
    
    std::vector<std::string> ListAudioDevices();

    std::unique_ptr<rtc::Thread> network_thread;
    std::unique_ptr<rtc::Thread> worker_thread;
    std::unique_ptr<rtc::Thread> signaling_thread;
    rtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    std::unique_ptr<webrtc::TaskQueueFactory> task_queue_factory;
    rtc::scoped_refptr<webrtc::AudioDeviceModule> adm;
    std::shared_ptr<EyesDetector> idect_;
};
