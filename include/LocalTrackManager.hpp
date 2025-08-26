#pragma once

#include "api/peer_connection_interface.h"
#include "api/create_peerconnection_factory.h"
#include "modules/audio_device/include/audio_device.h"
#include "modules/video_capture/video_capture_factory.h"
#include "modules/video_capture/video_capture.h"

#include <iostream>
#include <string>
#include <vector>

#include <export_api.hpp>

class EXPORT_CLASS_API LocalTrackManager {
public:
    enum class TrackType {
        Audio,
        Video
    };

    LocalTrackManager();

    // 디바이스 목록 출력
    std::vector<std::string> ListDevices(TrackType t);

    // 인덱스로 선택
    bool SelectDevice(TrackType t, int index);

    // 최종 Track 반환
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> GetTrack(TrackType t, int index);
    ~LocalTrackManager();

private:
    std::unique_ptr<rtc::Thread> network_thread;
    std::unique_ptr<rtc::Thread> worker_thread;
    std::unique_ptr<rtc::Thread> signaling_thread;
    rtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;

    std::vector<std::string> ListAudioDevices();
    std::vector<std::string> ListVideoDevices();
};
