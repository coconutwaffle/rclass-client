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

#include <api/media_stream_interface.h> // webrtc::AudioTrackInterface, webrtc::AudioTrackSinkInterface
#include <rtc_base/ref_counted_object.h>

#include "log.hpp"

/**
 * @brief WebRTC AudioTrack -> Qt6 QAudioSink 브리지
 * - WebRTC 오디오 콜백(별도 스레드)에서 들어오는 PCM을 QObject 스레드로 넘겨 QAudioSink에 write
 * - 포맷(샘플레이트/채널/비트)이 바뀌면 자동으로 재설정
 * - QML과의 연결은 비디오처럼 QVideoSink를 받는 방식이 없기 때문에,
 *   내부에서 QAudioSink를 생성/관리하고 volume/muted/device만 QML에 노출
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
    ~AudioTrackRenderer() override;

    // ---- WebRTC AudioTrackSinkInterface ----
    void OnData(const void* audio_data,
                int bits_per_sample,
                int sample_rate,
                size_t number_of_channels,
                size_t number_of_frames) override;

    // ---- Track attach/detach ----
    Q_INVOKABLE void attachTrack(webrtc::AudioTrackInterface* track);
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
    // WebRTC 콜백 스레드에서 넘어온 PCM을 QObject 스레드에서 처리
    void feedPcm(QByteArray data, int sampleRate, int channels, int bitsPerSample);

private:
    void ensureSink(int sampleRate, int channels, int bitsPerSample);
    void destroySink();

private:
    mutable QMutex mx_; // sink/io 보호 (객체 스레드에서만 생성/파괴)
    rtc::scoped_refptr<webrtc::AudioTrackInterface> track_;

    QAudioDevice device_ { QMediaDevices::defaultAudioOutput() };
    std::unique_ptr<QAudioSink> sink_;
    QIODevice* io_ = nullptr;
    QAudioFormat fmt_;

    float volume_ = 1.0f;
    bool muted_ = false;

    // 현재 설정된 포맷 캐시
    int curRate_ = 0;
    int curCh_   = 0;
    int curBits_ = 0;
};
