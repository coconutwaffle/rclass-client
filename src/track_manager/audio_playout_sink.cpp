#include "track_manager/audio_playout_sink.hpp"
#include "log.hpp"

namespace rclass {

namespace {
// WebRTC 오디오 트랙의 표준 포맷
constexpr int kSampleRateHz = 48000;
constexpr int kBitsPerSample = 16;
constexpr size_t kNumberOfChannels = 1;
}

std::vector<PlayoutDeviceInfo> AudioPlayoutSink::ListDevices() {
    std::vector<PlayoutDeviceInfo> devices;
    ma_context context;
    if (ma_context_init(NULL, 0, NULL, &context) != MA_SUCCESS) {
        LOGE("PLAYOUT_SINK", "Failed to initialize miniaudio context");
        return devices;
    }

    ma_device_info* pPlaybackDeviceInfos;
    ma_uint32 playbackDeviceCount;
    ma_device_info* pCaptureDeviceInfos;
    ma_uint32 captureDeviceCount;

    if (ma_context_get_devices(&context, &pPlaybackDeviceInfos, &playbackDeviceCount, &pCaptureDeviceInfos, &captureDeviceCount) != MA_SUCCESS) {
        LOGE("PLAYOUT_SINK", "Failed to get audio devices from miniaudio");
        ma_context_uninit(&context);
        return devices;
    }

    LOGI("PLAYOUT_SINK", "Found " << playbackDeviceCount << " playback devices.");
    for (ma_uint32 i = 0; i < playbackDeviceCount; ++i) {
        devices.push_back({ pPlaybackDeviceInfos[i].name, pPlaybackDeviceInfos[i].id });
    }

    ma_context_uninit(&context);
    return devices;
}

AudioPlayoutSink::AudioPlayoutSink(const ma_device_id* pDeviceID) {
    if (pDeviceID) {
        playout_device_id_ = *pDeviceID;
        has_id_ = true;
    }
    if (!Init()) {
        LOGE("PLAYOUT_SINK", "Failed to initialize playout sink");
        throw std::runtime_error("Failed to initialize AudioPlayoutSink");
    }
}

AudioPlayoutSink::~AudioPlayoutSink() {
    Terminate();
}

bool AudioPlayoutSink::Init() {
    // 링 버퍼 초기화 (2초 분량)
    size_t buffer_size = kSampleRateHz * kNumberOfChannels * (kBitsPerSample / 8) * 2;
    ring_buffer_storage_.resize(buffer_size);
    if (ma_rb_init(ring_buffer_storage_.size(), ring_buffer_storage_.data(), NULL, &ring_buffer_) != MA_SUCCESS) {
        LOGE("PLAYOUT_SINK", "Failed to initialize ring buffer");
        return false;
    }

    ma_device_config device_config = ma_device_config_init(ma_device_type_playback);
    device_config.playback.format   = ma_format_s16;
    device_config.playback.channels = kNumberOfChannels;
    device_config.sampleRate        = kSampleRateHz;
    device_config.dataCallback      = data_callback;
    device_config.pUserData         = this;
    if (has_id_) {
        device_config.playback.pDeviceID = &playout_device_id_;
    }

    if (ma_device_init(NULL, &device_config, &device_) != MA_SUCCESS) {
        LOGE("PLAYOUT_SINK", "Failed to initialize playback device");
        return false;
    }

    if (ma_device_start(&device_) != MA_SUCCESS) {
        LOGE("PLAYOUT_SINK", "Failed to start playback device");
        ma_device_uninit(&device_);
        return false;
    }

    is_initialized_ = true;
    LOGI("PLAYOUT_SINK", "Successfully initialized and started playout device");
    return true;
}

void AudioPlayoutSink::Terminate() {
    if (is_initialized_) {
        ma_device_uninit(&device_);
        is_initialized_ = false;
    }
    ma_rb_uninit(&ring_buffer_);
}

void AudioPlayoutSink::OnData(const void* audio_data, int bits_per_sample, int sample_rate, size_t number_of_channels, size_t number_of_frames) {
    if (bits_per_sample != kBitsPerSample || sample_rate != kSampleRateHz || number_of_channels != kNumberOfChannels) {
        return;
    }
    
    size_t bytes_to_write = number_of_frames * number_of_channels * (bits_per_sample / 8);
    void* write_ptr = nullptr;
    
    ma_rb_acquire_write(&ring_buffer_, &bytes_to_write, &write_ptr);
    if (bytes_to_write > 0) {
        memcpy(write_ptr, audio_data, bytes_to_write);
    }
    ma_rb_commit_write(&ring_buffer_, bytes_to_write);
}

void AudioPlayoutSink::data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    (void)pInput;
    AudioPlayoutSink* self = static_cast<AudioPlayoutSink*>(pDevice->pUserData);
    self->ReadDataForPlayout(pOutput, frameCount);
}

void AudioPlayoutSink::ReadDataForPlayout(void* pOutput, ma_uint32 frameCount) {
    size_t bytes_to_read = frameCount * device_.playback.channels * ma_get_bytes_per_sample(device_.playback.format);
    void* read_ptr = nullptr;

    ma_rb_acquire_read(&ring_buffer_, &bytes_to_read, &read_ptr);
    if (bytes_to_read > 0) {
        memcpy(pOutput, read_ptr, bytes_to_read);
    }
    ma_rb_commit_read(&ring_buffer_, bytes_to_read);

    // 버퍼에 데이터가 부족하면 나머지는 무음으로 채움
    size_t total_bytes_requested = frameCount * device_.playback.channels * ma_get_bytes_per_sample(device_.playback.format);
    if (bytes_to_read < total_bytes_requested) {
        memset(static_cast<uint8_t*>(pOutput) + bytes_to_read, 0, total_bytes_requested - bytes_to_read);
    }
}

} // namespace rclass
