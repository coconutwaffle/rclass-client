#pragma once

#include <QObject>
#include <QPointer>
#include <QMutex>
#include <QByteArray>
#include <QAudioSink>
#include <QAudioFormat>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QMetaObject>
#include <QThread>

#include <api/media_stream_interface.h>   // webrtc::AudioTrackInterface, AudioTrackSinkInterface
#include <rtc_base/ref_counted_object.h>  // rtc::scoped_refptr

#include "log.hpp"

/**
 * @brief WebRTC AudioTrack -> Qt6 QAudioSink 브리지
 *  - WebRTC 콜백 스레드에서 들어온 PCM을 QObject 스레드에서 QAudioSink로 출력
 *  - 포맷 변경(레이트/채널/비트)에 대응
 */
class AudioTrackRenderer : public QObject, public webrtc::AudioTrackSinkInterface
{
    Q_OBJECT
    Q_PROPERTY(QAudioDevice outputDevice READ outputDevice WRITE setOutputDevice NOTIFY outputDeviceChanged)
    Q_PROPERTY(float volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)

public:
    explicit AudioTrackRenderer(webrtc::AudioTrackInterface* track = nullptr,
                                QObject* parent = nullptr);
    // 선택: scoped_refptr를 직접 받는 생성자
    explicit AudioTrackRenderer(const rtc::scoped_refptr<webrtc::AudioTrackInterface>& track,
                                QObject* parent = nullptr);

    ~AudioTrackRenderer() override;

    // ---- WebRTC AudioTrackSinkInterface ----
    void OnData(const void* audio_data,
                int bits_per_sample,
                int sample_rate,
                size_t number_of_channels,
                size_t number_of_frames) override;

    // ---- Track attach/detach ----
    Q_INVOKABLE void attachTrack(webrtc::AudioTrackInterface* track); // raw 포인터
    void attachTrack(const rtc::scoped_refptr<webrtc::AudioTrackInterface>& track); // scoped_refptr 오버로드
    Q_INVOKABLE void attachTrackFromPointer(qint64 trackPtr);
    Q_INVOKABLE void detachTrack();

    // ---- Properties ----
    QAudioDevice outputDevice() const { return device_; }
    void setOutputDevice(const QAudioDevice& dev);

    float volume() const { return volume_; }
    void setVolume(float v);

    bool muted() const { return muted_; }
    void setMuted(bool m);

Q_SIGNALS:
    void outputDeviceChanged();
    void volumeChanged();
    void mutedChanged();
    void formatChanged(int sampleRate, int channels, int bitsPerSample);

private Q_SLOTS:
    void feedPcm(QByteArray data, int sampleRate, int channels, int bitsPerSample);

private:
    void ensureSink(int sampleRate, int channels, int bitsPerSample);
    void destroySink();

private:
    mutable QMutex mx_;
    rtc::scoped_refptr<webrtc::AudioTrackInterface> track_; // ✅ 일관되게 scoped_refptr 사용

    QAudioDevice device_ { QMediaDevices::defaultAudioOutput() };
    std::unique_ptr<QAudioSink> sink_;
    QIODevice* io_ = nullptr;
    QAudioFormat fmt_;

    float volume_ = 1.0f;
    bool muted_ = false;

    int curRate_ = 0;
    int curCh_   = 0;
    int curBits_ = 0;
};
