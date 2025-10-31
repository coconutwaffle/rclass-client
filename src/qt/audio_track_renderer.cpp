#include "qt/audio_track_renderer.hpp"
#include <log.hpp>

using namespace std;

AudioTrackRenderer::AudioTrackRenderer(webrtc::AudioTrackInterface* track, QObject* parent)
    : QObject(parent)
    , track_(track) // raw -> scoped_refptr로 보관
{
    if (track_)
        attachTrack(track_.get()); // ✅ scoped_refptr에서 raw 포인터 추출
}

AudioTrackRenderer::AudioTrackRenderer(const rtc::scoped_refptr<webrtc::AudioTrackInterface>& track,
                                       QObject* parent)
    : QObject(parent)
    , track_(track)
{
    if (track_)
        attachTrack(track_.get()); // ✅
}

AudioTrackRenderer::~AudioTrackRenderer()
{
    detachTrack();
    QMutexLocker lk(&mx_);
    destroySink();
}

void AudioTrackRenderer::attachTrack(webrtc::AudioTrackInterface* track)
{
    LOGI("AudioTrackRenderer", "attachTrackFromPointer called, track="<< track);
    // raw → scoped_refptr에 보관
    if (track_ == track) // 같은 포인터면 무시
        return;

    if (track_) {
        track_->RemoveSink(this);
    }

    track_ = track; // ref 증가 (scoped_refptr)
    if (track_) {
        track_->AddSink(this);
    }
}

void AudioTrackRenderer::attachTrack(const rtc::scoped_refptr<webrtc::AudioTrackInterface>& track)
{
    // 오버로드: scoped_refptr 직접 처리
    if (track_ == track.get())
        return;

    if (track_) {
        track_->RemoveSink(this);
    }

    track_ = track; // 복사 시 ref 증가
    if (track_) {
        track_->AddSink(this);
    }
}

void AudioTrackRenderer::attachTrackFromPointer(qint64 trackPtr)
{
    auto* t = reinterpret_cast<webrtc::AudioTrackInterface*>(trackPtr);
    attachTrack(t);
}

void AudioTrackRenderer::detachTrack()
{
    LOGI("AudioTrackRenderer", "detachTrack() called, track="<< track_.get());
    if (track_) {
        track_->RemoveSink(this);
        track_ = nullptr; // ref 감소 → 필요 시 해제
    }
}

void AudioTrackRenderer::setOutputDevice(const QAudioDevice& dev)
{
    {
        QMutexLocker lk(&mx_);
        if (device_ == dev)
            return;
        device_ = dev;
    }
    QMetaObject::invokeMethod(this, [this](){
        QMutexLocker lk(&mx_);
        destroySink();
        curRate_ = curCh_ = curBits_ = 0;
    }, Qt::QueuedConnection);

    Q_EMIT outputDeviceChanged();
}

void AudioTrackRenderer::setVolume(float v)
{
    if (v < 0.f) v = 0.f;
    if (v > 1.f) v = 1.f;

    bool changed = false;
    {
        QMutexLocker lk(&mx_);
        if (qFuzzyCompare(volume_, v)) return;
        volume_ = v;
        changed = true;
        if (sink_)
            sink_->setVolume(muted_ ? 0.f : volume_);
    }
    if (changed) Q_EMIT volumeChanged();
}

void AudioTrackRenderer::setMuted(bool m)
{
    bool changed = false;
    {
        QMutexLocker lk(&mx_);
        if (muted_ == m) return;
        muted_ = m;
        changed = true;
        if (sink_)
            sink_->setVolume(muted_ ? 0.f : volume_);
    }
    if (changed) Q_EMIT mutedChanged();
}

void AudioTrackRenderer::destroySink()
{
    if (sink_) {
        sink_->stop();
        io_ = nullptr;
        sink_.reset();
    }
}

void AudioTrackRenderer::ensureSink(int sampleRate, int channels, int /*bitsPerSample*/)
{
    Q_ASSERT(thread() == QThread::currentThread());

    const int wantBits = 16; // Qt 출력은 S16 고정

    if (sink_ &&
        curRate_ == sampleRate &&
        curCh_   == channels &&
        curBits_ == wantBits &&
        io_ != nullptr) {
        return;
    }

    destroySink();

    fmt_.setSampleRate(sampleRate);
    fmt_.setChannelCount(channels);
    fmt_.setSampleFormat(QAudioFormat::Int16);

    sink_ = std::make_unique<QAudioSink>(device_, fmt_);
    sink_->setVolume(muted_ ? 0.f : volume_);
    io_ = sink_->start();

    curRate_ = sampleRate;
    curCh_   = channels;
    curBits_ = wantBits;

    Q_EMIT formatChanged(curRate_, curCh_, curBits_);
}

void AudioTrackRenderer::OnData(const void* audio_data,
                                int bits_per_sample,
                                int sample_rate,
                                size_t number_of_channels,
                                size_t number_of_frames)
{
    const size_t num_samples = number_of_frames * number_of_channels;
    const size_t bytes_in    = (num_samples * bits_per_sample) / 8;

    QByteArray payload;
    payload.resize(static_cast<int>(bytes_in));
    memcpy(payload.data(), audio_data, bytes_in);

    QMetaObject::invokeMethod(this, [this, payload, sample_rate, number_of_channels, bits_per_sample]() {
        feedPcm(payload, sample_rate, static_cast<int>(number_of_channels), bits_per_sample);
    }, Qt::QueuedConnection);
}

void AudioTrackRenderer::feedPcm(QByteArray data, int sampleRate, int channels, int bitsPerSample)
{
    QMutexLocker lk(&mx_);
    ensureSink(sampleRate, channels, bitsPerSample);

    if (!io_) return;

    QByteArray out;
    const char* inPtr = data.constData();

    if (bitsPerSample == 16) {
        out = std::move(data);
    } else if (bitsPerSample == 32) {
        // float32 (-1..1) 가정 → int16 변환
        const int samples = data.size() / 4;
        out.resize(samples * 2);
        const float* fin = reinterpret_cast<const float*>(inPtr);
        int16_t* fout = reinterpret_cast<int16_t*>(out.data());
        for (int i = 0; i < samples; ++i) {
            float v = fin[i];
            if (v > 1.f) v = 1.f;
            if (v < -1.f) v = -1.f;
            fout[i] = static_cast<int16_t>(v * 32767.0f);
        }
    } else {
        // 미지원 비트심도는 드롭
        return;
    }

    if (!sink_) return;

    qint64 toWrite = out.size();
    const char* ptr = out.constData();

    while (toWrite > 0) {
        if (!io_) break;
        const qint64 wrote = io_->write(ptr, toWrite);
        if (wrote <= 0) break;

        toWrite -= wrote;
        ptr += wrote;

        if (sink_->bytesFree() < 512) break; // 지연 누적 방지
    }
}
