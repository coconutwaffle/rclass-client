#pragma once

#include <api/media_stream_interface.h>
#include <vector>
#include <string>
#include <memory>

#include "audio_capture/miniaudio.h"

namespace rclass {

// miniaudio 재생 장치 정보를 저장하기 위한 구조체
struct PlayoutDeviceInfo {
    std::string name;
    ma_device_id id;
};

class AudioPlayoutSink : public webrtc::AudioTrackSinkInterface {
public:
    // PlayoutDeviceInfo 목록을 반환하는 정적 메서드
    static std::vector<PlayoutDeviceInfo> ListDevices();

    // 생성자: 특정 장치 ID로 초기화
    explicit AudioPlayoutSink(const ma_device_id* pDeviceID);
    ~AudioPlayoutSink() override;

    // 오디오 트랙에서 데이터를 수신하는 콜백
    void OnData(const void* audio_data,
                int bits_per_sample,
                int sample_rate,
                size_t number_of_channels,
                size_t number_of_frames) override;

private:
    bool Init();
    void Terminate();

    // miniaudio가 재생할 데이터를 요청하기 위해 호출하는 콜백
    static void data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);
    void ReadDataForPlayout(void* pOutput, ma_uint32 frameCount);

    ma_device device_;
    ma_device_id playout_device_id_;
    bool has_id_ = false;
    bool is_initialized_ = false;

    // 스레드 안전한 링 버퍼
    ma_rb ring_buffer_;
    std::vector<uint8_t> ring_buffer_storage_;
};

} // namespace rclass
