#pragma once

#include <QObject>
#include <QPointer>
#include <QVideoSink>
#include <QVideoFrame>
#include <QImage>
#include <QByteArray>
#include <QMutex>
#include <QMutexLocker>
#include <QMetaObject>
#include <QThread>
#include <QAtomicInteger>
#include <array>
#include <atomic>
#include <QDebug>

#include "raw_frame.hpp"
#include <api/media_stream_interface.h>
#include <log.hpp>

/**
 * @brief Qt6 렌더러: RawVideoSink ↔ QVideoSink (zero-copy & fast)
 *
 * - WebRTC(YUV) → libyuv(RGBA, 우리 슬롯 버퍼에 직접) → QImage(참조) → QVideoFrame
 * - QImage cleanup 콜백에서 슬롯 자동 반납 → 추가 복사 0회
 * - 풀 포화시 프레임 드롭, FPS 쓰로틀(선택)로 백프레셔
 */
class VideoTrackRenderer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVideoSink* videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)

public:
    static constexpr int POOL_SIZE = 8;
    static constexpr int STRIDE_ALIGN = 64; // bytes

    explicit VideoTrackRenderer(webrtc::VideoTrackInterface *track = nullptr,
                                QObject *parent = nullptr)
        : QObject(parent), track_(track)
    {
        using namespace rclass;

        for (auto &slot : pool_) {
            slot.data.resize(1);
            slot.inUse.storeRelaxed(false);
        }

        // 요청: 빈 슬롯 + 정렬 stride + 드롭/쓰로틀 적용
        req_ = [this](int w, int h, int64_t ts_us) -> ARGBView {
            // FPS 쓰로틀 (옵션)
            if (throttleFps_.load() > 0) {
                const int fps = throttleFps_.load();
                const int64_t minInterval = 1'000'000 / fps; // us
                const int64_t last = lastAcceptedUs_.load();
                if (ts_us - last < minInterval) {
                    return {}; // 쓰로틀: 프레임 드롭
                }
                // optimistic update (경합 시 약간 널뛰기해도 무방)
                lastAcceptedUs_.store(ts_us);
            }

            QMutexLocker lk(&mx_);
            PoolSlot* chosen = nullptr;
            for (auto &slot : pool_) {
                if (!slot.inUse.testAndSetRelaxed(false, true)) {
                    chosen = &slot;
                    break;
                }
            }
            // 포화: 드롭 (추가 복사/재사용 없이 깔끔히 버림)
            if (!chosen) return {};

            // stride 64B 정렬 (SIMD 친화)
            const int rowBytes = w * 4;
            const int stride   = ((rowBytes + (STRIDE_ALIGN-1)) / STRIDE_ALIGN) * STRIDE_ALIGN;
            const int need     = stride * h;
            if (chosen->data.size() < need) chosen->data.resize(need);

            chosen->w = w; chosen->h = h; chosen->stride = stride; chosen->ts_us = ts_us;

            return rclass::ARGBView{
                reinterpret_cast<uint8_t*>(chosen->data.data()),
                stride, w, h, ts_us
            };
        };

        // 완료: 우리 슬롯이 아니면 폐기, 맞으면 GUI로 전송
        on_ = [this](const rclass::ARGBView &v) {
            if (!v) return;
            if (!isActive_.loadRelaxed()) return;

            PoolSlot* slot = nullptr;
            {
                QMutexLocker lk(&mx_);
                for (auto &s : pool_) {
                    if (reinterpret_cast<const uint8_t*>(s.data.constData()) == v.data) {
                        slot = &s; break;
                    }
                }
            }
            if (!slot) return; // scratch 등은 폐기

            const int w = slot->w;
            const int h = slot->h;
            const int stride = slot->stride;
            const qint64 ts_us = slot->ts_us;

            // GUI 스레드로 큐잉하여 QVideoSink 호출
            QMetaObject::invokeMethod(
                this,
                [this, slot, w, h, stride, ts_us]() {
                    if (!isActive_.loadRelaxed()) {
                        slot->inUse.storeRelaxed(false);
                        return;
                    }
                    QVideoSink* sinkLocal = sink_;
                    if (!sinkLocal) {
                        slot->inUse.storeRelaxed(false);
                        return;
                    }

                    // QImage를 슬롯 메모리를 "참조"하도록 생성 (복사 없음)
                    // cleanup 콜백에서 슬롯 반납
                    auto* bufferPtr = reinterpret_cast<const uchar*>(slot->data.constData());
                    // qDebug() << "VideoTrackRenderer: Creating QImage for sink" << sinkLocal
                    //          << "with buffer" << bufferPtr
                    //          << "w:" << w << "h:" << h << "stride:" << stride;

                    auto hold = new ImageHold{slot, this};
                    inUseCount_.fetchAndAddRelaxed(1);

                    QImage img(bufferPtr,
                               w, h, stride,
                               QImage::Format_ARGB32, // J420ToARGB/I420ToARGB는 non-premultiplied ARGB를 생성
                               &VideoTrackRenderer::imageCleanup, hold);

                    // slot 메모리를 직접 참조하는 QImage (복사 없음)
                    QImage img(
                        reinterpret_cast<uchar*>(slot->data.data()),
                        slot->w, slot->h, slot->stride,
                        QImage::Format_ARGB32_Premultiplied,
                        &VideoTrackRenderer::imageCleanup, hold
                    );

                    // QImage → QVideoFrame 래핑
                    QVideoFrame frame(img);
#if (QT_VERSION >= QT_VERSION_CHECK(6, 5, 0))
                    // QVideoFrame 타임스탬프는 ns 기대. RawVideoSink는 us를 넘기므로 *1000.
                    frame.setStartTime(ts_us * 1000);
#endif
                    if (!gotFirst_) { gotFirst_ = true; Q_EMIT firstFrameArrived(); }

                    sinkLocal->setVideoFrame(frame);
                    // 반납은 cleanup에서!
                },
                Qt::QueuedConnection);
        };

        raw_ = std::make_unique<rclass::RawVideoSink>(req_, on_, rclass::Range::Limited601);
        isActive_.storeRelaxed(true);

        if (track_) attachTrack(track);
    }

    ~VideoTrackRenderer() override {
        qDebug() << "VideoTrackRenderer: Destructor for" << this;
    }

    // ----- API -----
    QVideoSink* videoSink() {
        QMutexLocker lk(&mx_);
        return sink_;
    }

    void setVideoSink(QVideoSink* sink) {
        Q_ASSERT(thread() == QThread::currentThread());
        QMutexLocker lk(&mx_);
        if (sink_ == sink) return;
        sink_ = sink;
        Q_EMIT videoSinkChanged();
    }

    Q_INVOKABLE void attachTrack(webrtc::VideoTrackInterface* track) {
        QMutexLocker lk(&mx_);
        if (track_ == track)
            return;
        auto raw_sink = raw_.get();
        if (track_)
        { 
            if(raw_sink) track_->RemoveSink(raw_sink);
        }

        track_ = track;
        if (track_) {
            if(raw_sink) track_->AddOrUpdateSink(raw_sink, rtc::VideoSinkWants{});
            gotFirst_ = false;
            isActive_.storeRelaxed(true);
        }
    }

    Q_INVOKABLE void attachTrackFromPointer(quintptr trackPtr) {
        auto* track = reinterpret_cast<webrtc::VideoTrackInterface*>(trackPtr);
        attachTrack(track);
    }

    Q_INVOKABLE void detachTrack() {
        detachTrack_raw();
    }

    Q_INVOKABLE void flushAndClear() {
        Q_ASSERT(thread() == QThread::currentThread());
        QMutexLocker lk(&mx_);
        if (sink_) {
            qDebug() << "VideoTrackRenderer: Flushing with a null frame for" << this;
            sink_->setVideoFrame(QVideoFrame());
        }
    }

    Q_INVOKABLE void safeDestroy() {
        Q_ASSERT(thread() == QThread::currentThread());
        // testAndSetRelaxed(false, true)는 첫 호출에만 true를 반환합니다.
        // 만약 false를 반환했다면, 이미 파괴 절차가 시작되었다는 의미입니다.
        if (!isDying_.testAndSetRelaxed(false, true)) {
            return; // 이미 파괴 중이므로 아무것도 하지 않음
        }

        qDebug() << "VideoTrackRenderer: safeDestroy called for" << this;
        isActive_.storeRelaxed(false);
        detachTrack_raw();

        if (inUseCount_.loadRelaxed() == 0) {
            qDebug() << "VideoTrackRenderer: No buffers in use, deleting later" << this;
            deleteLater();
        } else {
            qDebug() << "VideoTrackRenderer: Buffers still in use (" << inUseCount_.loadRelaxed() << "), deferring deletion for" << this;
        }
    }

    // 옵션: 색역
    void setRange(rclass::Range r) {
        if (raw_) raw_->setRange(r);
    }

    // 옵션: FPS 쓰로틀(0=비활성, 기본 0)
    void setThrottleFps(int fps) {
        throttleFps_.store(fps);
    }

Q_SIGNALS:
    void firstFrameArrived();
    void videoSinkChanged();

private:
    void detachTrack_raw() {
        QMutexLocker lk(&mx_);
        if (track_) {
            auto raw_sink = raw_.get();
            if(raw_sink) track_->RemoveSink(raw_sink);
            track_ = nullptr;
        }
    }

    struct PoolSlot {
        QByteArray data;            // RGBA 픽셀 버퍼
        int w = 0;
        int h = 0;
        int stride = 0;
        qint64 ts_us = 0;           // µs
        QAtomicInteger<bool> inUse{false};
    };

    // QImage가 해제될 때 호출되는 cleanup에서 사용할 홀더
    struct ImageHold {
        PoolSlot* slot = nullptr;
        VideoTrackRenderer* renderer = nullptr;
    };

    static void imageCleanup(void* info) {
        auto* hold = static_cast<ImageHold*>(info);
        if (hold && hold->slot && hold->renderer) {
            // qDebug() << "VideoTrackRenderer: Reclaiming buffer"
            //          << reinterpret_cast<const uchar*>(hold->slot->data.constData())
            //          << "for renderer" << hold->renderer;

            hold->slot->inUse.storeRelaxed(false);
            const int prevCount = hold->renderer->inUseCount_.fetchAndSubRelaxed(1);

            if (hold->renderer->isDying_.loadRelaxed() && prevCount == 1) {
                qDebug() << "VideoTrackRenderer: Last buffer reclaimed, deleting later" << hold->renderer;
                QMetaObject::invokeMethod(hold->renderer, "deleteLater", Qt::QueuedConnection);
            }
        }
        delete hold; // 홀더 해제
    }

private:
    QMutex mx_;
    QPointer<QVideoSink> sink_;
    rtc::scoped_refptr<webrtc::VideoTrackInterface> track_;

    std::unique_ptr<rclass::RawVideoSink> raw_;
    rclass::RequestARGBBuffer req_;
    rclass::ARGBReadyCallback on_;

    std::array<PoolSlot, POOL_SIZE> pool_;
    bool gotFirst_ = false;
    QAtomicInteger<bool> isActive_{false};
    QAtomicInteger<bool> isDying_{false};
    QAtomicInteger<int> inUseCount_{0};
};
