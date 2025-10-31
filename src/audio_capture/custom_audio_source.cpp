#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_IMPLEMENTATION
#include "audio_capture/miniaudio.h"

#include "audio_capture/custom_audio_source.hpp"
#include "log.hpp"
#include <rtc_base/checks.h>

namespace rclass {

namespace {
// WebRTC가 선호하는 오디오 설정
constexpr int kSampleRateHz = 48000;
constexpr int kBitsPerSample = 16;
constexpr size_t kNumberOfChannels = 1; // 모노
}

// 정적 팩토리 메서드
rtc::scoped_refptr<CustomAudioTrackSource> CustomAudioTrackSource::Create(const ma_device_id* pDeviceID) {
    rtc::scoped_refptr<CustomAudioTrackSource> source(new rtc::RefCountedObject<CustomAudioTrackSource>(pDeviceID));
    if (!source->Init()) {
        LOGE("CUSTOM AUDIO", "Failed to initialize custom audio source");
        return nullptr;
    }
    return source;
}

// miniaudio를 사용하여 장치 목록 가져오기
std::vector<AudioDeviceInfo> CustomAudioTrackSource::ListDevices() {
    std::vector<AudioDeviceInfo> devices;
    ma_context context;
    if (ma_context_init(NULL, 0, NULL, &context) != MA_SUCCESS) {
        LOGE("CUSTOM AUDIO", "Failed to initialize miniaudio context");
        return devices;
    }

    ma_device_info* pPlaybackDeviceInfos;
    ma_uint32 playbackDeviceCount;
    ma_device_info* pCaptureDeviceInfos;
    ma_uint32 captureDeviceCount;

    if (ma_context_get_devices(&context, &pPlaybackDeviceInfos, &playbackDeviceCount, &pCaptureDeviceInfos, &captureDeviceCount) != MA_SUCCESS) {
        LOGE("CUSTOM AUDIO", "Failed to get audio devices from miniaudio");
        ma_context_uninit(&context);
        return devices;
    }

    LOGI("CUSTOM AUDIO", "Found " << captureDeviceCount << " capture devices.");
    for (ma_uint32 i = 0; i < captureDeviceCount; ++i) {
        devices.push_back({ pCaptureDeviceInfos[i].name, pCaptureDeviceInfos[i].id });
        
        // --- 장치 상세 정보 로깅 ---
        ma_device_info deviceInfo;
        if (ma_context_get_device_info(&context, ma_device_type_capture, &pCaptureDeviceInfos[i].id, &deviceInfo) != MA_SUCCESS) {
            LOGE(string_format("Device %u", i), "Failed to get detailed info for " << pCaptureDeviceInfos[i].name);
            continue;
        }

        LOGI(string_format("Device %u", i), "Name: " << deviceInfo.name);
        LOGI(string_format("Device %u", i), "Is Default: " << (deviceInfo.isDefault ? "Yes" : "No"));

        for (ma_uint32 j = 0; j < deviceInfo.nativeDataFormatCount; ++j) {
            LOGI(string_format("Device %u", i), "  Format " << j << ": "
                << "Format=" << ma_get_format_name(deviceInfo.nativeDataFormats[j].format)
                << ", Channels=" << deviceInfo.nativeDataFormats[j].channels
                << ", SampleRate=" << deviceInfo.nativeDataFormats[j].sampleRate);
        }
    }

    ma_context_uninit(&context);
    return devices;
}

// 생성자
CustomAudioTrackSource::CustomAudioTrackSource(const ma_device_id* pDeviceID) {
    if (pDeviceID) {
        capture_device_id_ = *pDeviceID;
        has_id_ = true;
    } else {
        has_id_ = false;
    }
}

// 소멸자
CustomAudioTrackSource::~CustomAudioTrackSource() {
    Terminate();
}

bool CustomAudioTrackSource::Init() {
    ma_backend backends[] = {
        ma_backend_wasapi
    };
    if (ma_context_init(backends, sizeof(backends)/sizeof(backends[0]), NULL, &context_) != MA_SUCCESS) {
        LOGE("CUSTOM AUDIO", "Failed to initialize WASAPI backend.");
        return false;
    }

    LOGI("CUSTOM AUDIO", "Initialized miniaudio context with backend: " << ma_get_backend_name(context_.backend));

    device_config_ = ma_device_config_init(ma_device_type_capture);
    
    // miniaudio가 장치의 네이티브 포맷을 사용하도록 하되, 샘플 레이트는 WebRTC에 맞게 48000Hz로 요청.
    // miniaudio가 내부적으로 리샘플링을 처리해 줄 것입니다.
    device_config_.capture.format   = ma_format_unknown;
    device_config_.capture.channels = 0;
    device_config_.sampleRate       = kSampleRateHz;

    device_config_.dataCallback     = data_callback;
    device_config_.pUserData        = this;

    if(has_id_) {
        device_config_.capture.pDeviceID = &capture_device_id_;
    }

    if (ma_device_init(&context_, &device_config_, &device_) != MA_SUCCESS) {
        LOGE("CUSTOM AUDIO", "Failed to initialize miniaudio device with selected backend.");
        ma_context_uninit(&context_);
        return false;
    }

    LOGI("CUSTOM AUDIO", "Device opened with native format=" << ma_get_format_name(device_.capture.format) << ", channels=" << device_.capture.channels << ", sampleRate=" << device_.sampleRate);

    if (ma_device_start(&device_) != MA_SUCCESS) {
        LOGE("CUSTOM AUDIO", "Failed to start miniaudio device");
        ma_device_uninit(&device_);
        ma_context_uninit(&context_);
        return false;
    }

    is_initialized_ = true;
    LOGI("CUSTOM AUDIO", "Successfully initialized and started custom audio device");
    return true;
}

void CustomAudioTrackSource::Terminate() {
    if (is_initialized_) {
        ma_device_uninit(&device_);
        ma_context_uninit(&context_); // 컨텍스트는 장치 다음에 해제
        is_initialized_ = false;
        LOGI("CUSTOM AUDIO", "Terminated custom audio device and context");
    }
}

// 정적 콜백 함수 (miniaudio에서 호출)
void CustomAudioTrackSource::data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    (void)pOutput;
    CustomAudioTrackSource* self = static_cast<CustomAudioTrackSource*>(pDevice->pUserData);
    self->OnData(pInput, frameCount, pDevice->sampleRate, pDevice->capture.channels);
}

// 실제 데이터 처리 및 변환
void CustomAudioTrackSource::OnData(const void* pFrames, ma_uint32 frameCount, int sampleRate, int channels) {
    if (sampleRate != kSampleRateHz) {
        // miniaudio가 리샘플링을 처리하므로 이 경우는 발생하지 않아야 함
        return;
    }

    // 변환 후의 데이터는 항상 1채널(모노) s16 포맷임
    conversion_buffer_.resize(frameCount);

    ma_format format = device_.capture.format;
    int input_channels = device_.capture.channels;

    for (ma_uint32 i = 0; i < frameCount; ++i) {
        float mono_sample_f32 = 0.0f;

        // 1. 포맷과 채널 수에 따라 모노 샘플(float)로 변환
        if (format == ma_format_f32) {
            const float* frame = static_cast<const float*>(pFrames) + i * input_channels;
            if (input_channels >= 2) {
                mono_sample_f32 = (frame[0] + frame[1]) / 2.0f; // 스테레오 -> 모노
            } else {
                mono_sample_f32 = frame[0];
            }
        } else if (format == ma_format_s32) {
            const int32_t* frame = static_cast<const int32_t*>(pFrames) + i * input_channels;
            if (input_channels >= 2) {
                mono_sample_f32 = ((frame[0] / 2147483648.0f) + (frame[1] / 2147483648.0f)) / 2.0f;
            } else {
                mono_sample_f32 = frame[0] / 2147483648.0f;
            }
        } else if (format == ma_format_s16) {
            const int16_t* frame = static_cast<const int16_t*>(pFrames) + i * input_channels;
             if (input_channels >= 2) {
                mono_sample_f32 = ((frame[0] / 32768.0f) + (frame[1] / 32768.0f)) / 2.0f;
            } else {
                mono_sample_f32 = frame[0] / 32768.0f;
            }
        }
        // ... 다른 포맷에 대한 변환 로직 추가 가능 ...

        // 2. float 샘플을 s16으로 클리핑 및 변환
        if (mono_sample_f32 > 1.0f) mono_sample_f32 = 1.0f;
        if (mono_sample_f32 < -1.0f) mono_sample_f32 = -1.0f;
        conversion_buffer_[i] = static_cast<int16_t>(mono_sample_f32 * 32767.0f);
    }

    // 3. 변환된 데이터를 WebRTC 싱크로 전달
    webrtc::MutexLock lock(&sink_mutex_);
    for (auto* sink : sinks_) {
        sink->OnData(conversion_buffer_.data(), kBitsPerSample, kSampleRateHz, 1, frameCount);
    }
}

// webrtc::AudioSourceInterface 구현
webrtc::AudioSourceInterface::SourceState CustomAudioTrackSource::state() const {
    return kLive;
}

bool CustomAudioTrackSource::remote() const {
    return false;
}

void CustomAudioTrackSource::AddSink(webrtc::AudioTrackSinkInterface* sink) {
    webrtc::MutexLock lock(&sink_mutex_);
    sinks_.push_back(sink);
}

void CustomAudioTrackSource::RemoveSink(webrtc::AudioTrackSinkInterface* sink) {
    webrtc::MutexLock lock(&sink_mutex_);
    sinks_.erase(std::remove(sinks_.begin(), sinks_.end(), sink), sinks_.end());
}

void CustomAudioTrackSource::RegisterObserver(webrtc::ObserverInterface* observer) {
    webrtc::MutexLock lock(&observer_mutex_);
    RTC_DCHECK(!observer_);
    observer_ = observer;
}

void CustomAudioTrackSource::UnregisterObserver(webrtc::ObserverInterface* observer) {
    webrtc::MutexLock lock(&observer_mutex_);
    RTC_DCHECK_EQ(observer_, observer);
    observer_ = nullptr;
}

} // namespace rclass
