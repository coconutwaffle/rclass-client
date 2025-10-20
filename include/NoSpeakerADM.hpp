#pragma once
#include "modules/audio_device/include/audio_device.h"
#include "rtc_base/ref_counted_object.h"

namespace webrtc {

// 스피커(플레이아웃) 관련 기능은 전부 no-op(return 0), 나머지는 real_adm 위임
class NoSpeakerADM : public AudioDeviceModule {
 public:
  explicit NoSpeakerADM(rtc::scoped_refptr<AudioDeviceModule> real_adm)
      : real_adm_(std::move(real_adm)) {}

  // ===== 공통 / 초기화 =====
  int32_t ActiveAudioLayer(AudioLayer* audioLayer) const override {
    return real_adm_->ActiveAudioLayer(audioLayer);
  }
  int32_t RegisterAudioCallback(AudioTransport* audioCallback) override {
    return real_adm_->RegisterAudioCallback(audioCallback);
  }
  int32_t Init() override { return real_adm_->Init(); }
  int32_t Terminate() override { return real_adm_->Terminate(); }
  bool Initialized() const override { return real_adm_->Initialized(); }

  // ===== 장치 열거 =====
  int16_t PlayoutDevices() override { return 0; }
  int16_t RecordingDevices() override { return real_adm_->RecordingDevices(); }

  int32_t PlayoutDeviceName(uint16_t, char name[kAdmMaxDeviceNameSize],
                            char guid[kAdmMaxGuidSize]) override {
    if (name) name[0] = '\0';
    if (guid) guid[0] = '\0';
    return 0;
  }
  int32_t RecordingDeviceName(uint16_t index, char name[kAdmMaxDeviceNameSize],
                              char guid[kAdmMaxGuidSize]) override {
    return real_adm_->RecordingDeviceName(index, name, guid);
  }

  // ===== 장치 선택 =====
  int32_t SetPlayoutDevice(uint16_t) override { return 0; }
  int32_t SetPlayoutDevice(WindowsDeviceType) override { return 0; }
  int32_t SetRecordingDevice(uint16_t index) override {
    return real_adm_->SetRecordingDevice(index);
  }
  int32_t SetRecordingDevice(WindowsDeviceType device) override {
    return real_adm_->SetRecordingDevice(device);
  }

  // ===== 오디오 트랜스포트 초기화 =====
  int32_t PlayoutIsAvailable(bool* available) override {
    if (available) *available = false;
    return 0;
  }
  int32_t InitPlayout() override { return 0; }
  bool PlayoutIsInitialized() const override { return false; }
  int32_t RecordingIsAvailable(bool* available) override {
    return real_adm_->RecordingIsAvailable(available);
  }
  int32_t InitRecording() override { return real_adm_->InitRecording(); }
  bool RecordingIsInitialized() const override {
    return real_adm_->RecordingIsInitialized();
  }

  // ===== 트랜스포트 제어 =====
  int32_t StartPlayout() override { return 0; }
  int32_t StopPlayout() override { return 0; }
  bool Playing() const override { return false; }
  int32_t StartRecording() override { return real_adm_->StartRecording(); }
  int32_t StopRecording() override { return real_adm_->StopRecording(); }
  bool Recording() const override { return real_adm_->Recording(); }

  // ===== 믹서 초기화 =====
  int32_t InitSpeaker() override { return 0; }
  bool SpeakerIsInitialized() const override { return false; }
  int32_t InitMicrophone() override { return real_adm_->InitMicrophone(); }
  bool MicrophoneIsInitialized() const override {
    return real_adm_->MicrophoneIsInitialized();
  }

  // ===== 스피커 볼륨 =====
  int32_t SpeakerVolumeIsAvailable(bool* available) override {
    if (available) *available = false;
    return 0;
  }
  int32_t SetSpeakerVolume(uint32_t) override { return 0; }
  int32_t SpeakerVolume(uint32_t* volume) const override {
    if (volume) *volume = 0;
    return 0;
  }
  int32_t MaxSpeakerVolume(uint32_t* maxVolume) const override {
    if (maxVolume) *maxVolume = 0;
    return 0;
  }
  int32_t MinSpeakerVolume(uint32_t* minVolume) const override {
    if (minVolume) *minVolume = 0;
    return 0;
  }

  // ===== 마이크 볼륨 =====
  int32_t MicrophoneVolumeIsAvailable(bool* available) override {
    return real_adm_->MicrophoneVolumeIsAvailable(available);
  }
  int32_t SetMicrophoneVolume(uint32_t volume) override {
    return real_adm_->SetMicrophoneVolume(volume);
  }
  int32_t MicrophoneVolume(uint32_t* volume) const override {
    return real_adm_->MicrophoneVolume(volume);
  }
  int32_t MaxMicrophoneVolume(uint32_t* maxVolume) const override {
    return real_adm_->MaxMicrophoneVolume(maxVolume);
  }
  int32_t MinMicrophoneVolume(uint32_t* minVolume) const override {
    return real_adm_->MinMicrophoneVolume(minVolume);
  }

  // ===== 스피커 음소거 =====
  int32_t SpeakerMuteIsAvailable(bool* available) override {
    if (available) *available = false;
    return 0;
  }
  int32_t SetSpeakerMute(bool) override { return 0; }
  int32_t SpeakerMute(bool* enabled) const override {
    if (enabled) *enabled = false;
    return 0;
  }

  // ===== 마이크 음소거 =====
  int32_t MicrophoneMuteIsAvailable(bool* available) override {
    return real_adm_->MicrophoneMuteIsAvailable(available);
  }
  int32_t SetMicrophoneMute(bool enable) override {
    return real_adm_->SetMicrophoneMute(enable);
  }
  int32_t MicrophoneMute(bool* enabled) const override {
    return real_adm_->MicrophoneMute(enabled);
  }

  // ===== 스테레오 =====
  int32_t StereoPlayoutIsAvailable(bool* available) const override {
    if (available) *available = false;
    return 0;
  }
  int32_t SetStereoPlayout(bool) override { return 0; }
  int32_t StereoPlayout(bool* enabled) const override {
    if (enabled) *enabled = false;
    return 0;
  }

  int32_t StereoRecordingIsAvailable(bool* available) const override {
    return real_adm_->StereoRecordingIsAvailable(available);
  }
  int32_t SetStereoRecording(bool enable) override {
    return real_adm_->SetStereoRecording(enable);
  }
  int32_t StereoRecording(bool* enabled) const override {
    return real_adm_->StereoRecording(enabled);
  }

  // ===== 지연 =====
  int32_t PlayoutDelay(uint16_t* delayMS) const override {
    if (delayMS) *delayMS = 0;
    return 0;
  }

  // ===== Android 이펙트 =====
  bool BuiltInAECIsAvailable() const override {
    return real_adm_->BuiltInAECIsAvailable();
  }
  bool BuiltInAGCIsAvailable() const override {
    return real_adm_->BuiltInAGCIsAvailable();
  }
  bool BuiltInNSIsAvailable() const override {
    return real_adm_->BuiltInNSIsAvailable();
  }
  int32_t EnableBuiltInAEC(bool enable) override {
    return real_adm_->EnableBuiltInAEC(enable);
  }
  int32_t EnableBuiltInAGC(bool enable) override {
    return real_adm_->EnableBuiltInAGC(enable);
  }
  int32_t EnableBuiltInNS(bool enable) override {
    return real_adm_->EnableBuiltInNS(enable);
  }

  // ===== 통계 =====
  absl::optional<Stats> GetStats() const override {
    return real_adm_->GetStats();
  }

#if defined(WEBRTC_IOS)
  int GetPlayoutAudioParameters(AudioParameters* params) const override {
    if (params) *params = AudioParameters();
    return 0;
  }
  int GetRecordAudioParameters(AudioParameters* params) const override {
    return real_adm_->GetRecordAudioParameters(params);
  }
#endif

 private:
  rtc::scoped_refptr<AudioDeviceModule> real_adm_;
};

// 간단 팩토리 함수
inline rtc::scoped_refptr<AudioDeviceModule> CreateNoSpeakerADM(
    rtc::scoped_refptr<AudioDeviceModule> real_adm) {
  return rtc::make_ref_counted<NoSpeakerADM>(std::move(real_adm));
}

}  // namespace webrtc
