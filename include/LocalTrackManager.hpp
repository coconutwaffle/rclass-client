#pragma once

// WebRTC Core
#include <api/peer_connection_interface.h>
#include <api/create_peerconnection_factory.h>
#include <modules/audio_device/include/audio_device.h>
#include <api/task_queue/default_task_queue_factory.h>

// STL
#include <string>
#include <vector>

// Local / Export
#include <export_api.hpp>
#include <opencv2/opencv.hpp>

class EXPORT_CLASS_API LocalTrackManager {
public:
    enum class TrackType {
        Audio,
        Video,
        VideoOpenCV
    };

    LocalTrackManager();

    // 디바이스 목록 출력
    std::vector<std::string> ListDevices(TrackType t);

    // 인덱스로 선택
    bool SelectDevice(TrackType t, int index);

    void test_cv();
    void test_cv_camera();
    // 최종 Track 반환
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> GetTrack(TrackType t, int index);
    ~LocalTrackManager();

private:
    std::unique_ptr<rtc::Thread> network_thread;
    std::unique_ptr<rtc::Thread> worker_thread;
    std::unique_ptr<rtc::Thread> signaling_thread;
    rtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    std::unique_ptr<webrtc::TaskQueueFactory> task_queue_factory;
    rtc::scoped_refptr<webrtc::AudioDeviceModule> adm;
    std::vector<std::string> ListAudioDevices();
    std::vector<std::string> ListVideoDevices();
    std::vector<std::string> ListOpenCvVideoDevices();
};
