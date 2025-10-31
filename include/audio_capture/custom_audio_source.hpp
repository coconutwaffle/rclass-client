#pragma once

#include <api/media_stream_interface.h>
#include <rtc_base/ref_counted_object.h>
#include <rtc_base/synchronization/mutex.h>
#include <vector>
#include <string>

#include "audio_capture/miniaudio.h"

namespace rclass {

// miniaudio에서 가져온 장치 정보를 저장하기 위한 구조체
struct AudioDeviceInfo {
    std::string name;
    ma_device_id id;
};

class CustomAudioTrackSource : public rtc::RefCountedObject<webrtc::AudioSourceInterface> {
public:
    // CustomAudioTrackSource 인스턴스를 생성하는 정적 팩토리 메서드
    static rtc::scoped_refptr<CustomAudioTrackSource> Create(const ma_device_id* pDeviceID);

    // miniaudio를 사용하여 사용 가능한 오디오 녹음 장치 목록을 반환하는 정적 메서드
    static std::vector<AudioDeviceInfo> ListDevices();

    // webrtc::AudioSourceInterface 구현
    SourceState state() const override;
    bool remote() const override;
    void AddSink(webrtc::AudioTrackSinkInterface* sink) override;
    void RemoveSink(webrtc::AudioTrackSinkInterface* sink) override;

    // webrtc::MediaSourceInterface implementation
    void RegisterObserver(webrtc::ObserverInterface* observer) override;
    void UnregisterObserver(webrtc::ObserverInterface* observer) override;

protected:
    // 생성자와 소멸자는 protected로 선언하여 rtc::RefCountedObject를 통해 관리
    explicit CustomAudioTrackSource(const ma_device_id* pDeviceID);
    ~CustomAudioTrackSource() override;

private:
    bool Init();
    void Terminate();
    
    // miniaudio 콜백에서 호출될 멤버 함수
    void OnData(const void* pFrames, ma_uint32 frameCount, int sampleRate, int channels);

    // miniaudio가 오디오 데이터를 전달하기 위해 호출하는 정적 콜백 함수
    static void data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);

    webrtc::Mutex sink_mutex_;
    std::vector<webrtc::AudioTrackSinkInterface*> sinks_ RTC_GUARDED_BY(sink_mutex_);

    webrtc::Mutex observer_mutex_;
    webrtc::ObserverInterface* observer_ RTC_GUARDED_BY(observer_mutex_) = nullptr;

    ma_device_config device_config_;
    ma_device device_;
    ma_context context_;
    bool is_initialized_ = false;
    ma_device_id capture_device_id_; // miniaudio가 내부적으로 복사하므로 포인터 대신 객체 저장
    bool has_id_ = false;

    std::vector<int16_t> conversion_buffer_;
};

} // namespace rclass
