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
#include <QVector>
#include <QAtomicInteger>
#include <array>
#include <QDebug>

#include "raw_frame.hpp"
#include <api/media_stream_interface.h>

/**
 * @brief Qt6 렌더러: RawVideoSink와 QVideoSink를 연결 (버퍼풀 + cleanup 기반 zero-copy)
 *
 * - WebRTC 콜백 스레드: YUV→ARGB 변환 시 우리 풀 슬롯 메모리에 직접 기록
 * - GUI 스레드: QImage가 슬롯 메모리를 "참조"하도록 생성(추가 복사 없음)
 * - QImage 해제 시점(cleanup 콜백)에서 슬롯을 자동 반납 → 수명 안전
 */
class VideoTrackRenderer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVideoSink* videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)

public:
    static constexpr int POOL_SIZE = 8; // 여유 있게 (드롭 정책 추가시 더 작게도 가능)

    explicit VideoTrackRenderer(webrtc::VideoTrackInterface *track = nullptr,
                                QObject *parent = nullptr)
        : QObject(parent), track_(track)
    {
        using namespace rclass;

        // 버퍼 풀 초기화
        for (auto &slot : pool_) {
            slot.data.resize(1);
            slot.inUse.storeRelaxed(false);
        }

        // WebRTC → RawVideoSink 버퍼 요청
        RequestARGBBuffer req = [this](int w, int h, int64_t ts_us) -> ARGBView {
            QMutexLocker lk(&mx_);
            PoolSlot* chosen = nullptr;

            // 빈 슬롯 찾기
            for (auto &slot : pool_) {
                if (!slot.inUse.testAndSetRelaxed(false, true)) {
                    chosen = &slot;
                    break;
                }
            }

            // (정책 1) 포화 시 프레임 드롭: view를 비워서 on_ready() 쪽에서 무시
            if (!chosen) {
                // qWarning() << "VideoTrackRenderer: pool full -> dropping frame";
                return {}; // 빈 뷰 반환 → RawVideoSink가 fallback 변환을 수행할 수 있으므로 on_ready에서 반드시 필터링
            }

            const int stride = w * 4;
            const int need   = stride * h;
            if (chosen->data.size() < need)
                chosen->data.resize(need);

            chosen->w   = w;
            chosen->h   = h;
            chosen->stride = stride;
            chosen->ts_us  = ts_us;

            return rclass::ARGBView{
                reinterpret_cast<uint8_t*>(chosen->data.data()),
                stride, w, h, ts_us
            };
        };

        // 변환 완료 콜백 (보통 WebRTC 워커/시그널링 스레드)
        ARGBReadyCallback on = [this](const rclass::ARGBView &v) {
            if (!v) return;
            if (!isActive_.loadRelaxed()) return;

            // v.data가 우리 풀 슬롯의 data인지 확인 (fallback/scratch로 변환된 건 무시)
            PoolSlot* slot = nullptr;
            {
                QMutexLocker lk(&mx_);
                for (auto &s : pool_) {
                    if (reinterpret_cast<const uint8_t*>(s.data.constData()) == v.data) {
                        slot = &s;
                        break;
                    }
                }
            }
            if (!slot) {
                // 우리 슬롯이 아니면 (RawVideoSink의 scratch 등) 사용하지 않음 → 드롭
                return;
            }

            // GUI 스레드로 큐잉하여 QVideoSink 호출
            QMetaObject::invokeMethod(
                this,
                [this, slot]() {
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
                    auto hold = new ImageHold{slot};
                    QImage img(reinterpret_cast<const uchar*>(slot->data.constData()),
                               slot->w, slot->h, slot->stride,
                               QImage::Format_ARGB32_Premultiplied,
                               &VideoTrackRenderer::imageCleanup, hold);

                    // QImage → QVideoFrame (복사 없음, 래퍼)
                    QVideoFrame frame(img);
#if (QT_VERSION >= QT_VERSION_CHECK(6, 5, 0))
                    // QVideoFrame 타임스탬프는 ns 기대. RawVideoSink는 us를 넘기므로 *1000.
                    frame.setStartTime(slot->ts_us * 1000);
#endif
                    if (!gotFirst_) {
                        gotFirst_ = true;
                        Q_EMIT firstFrameArrived();
                    }

                    sinkLocal->setVideoFrame(frame);
                    // ※ 여기서 slot을 반납하지 않습니다!
                    // QImage/QVideoFrame이 완전히 해제될 때 imageCleanup()에서 slot->inUse=false.
                },
                Qt::QueuedConnection);
        };

        raw_ = std::make_unique<rclass::RawVideoSink>(std::move(req), std::move(on));
        isActive_.storeRelaxed(true);

        if (track_)
            attachTrack(track);
    }

    ~VideoTrackRenderer() override {
        isActive_.storeRelaxed(false);
        detachTrack();
    }

    QVideoSink* videoSink() {
        QMutexLocker lk(&mx_);
        return sink_;
    }

    void setVideoSink(QVideoSink* sink) {
        Q_ASSERT(thread() == QThread::currentThread());
        QMutexLocker lk(&mx_);
        if (sink_ == sink)
            return;
        sink_ = sink;
        Q_EMIT videoSinkChanged();
    }

    Q_INVOKABLE void attachTrack(webrtc::VideoTrackInterface* track) {
        QMutexLocker lk(&mx_);
        if (track_ == track)
            return;
        if (track_)
            track_->RemoveSink(raw_.get());

        track_ = track;
        if (track_) {
            track_->AddOrUpdateSink(raw_.get(), rtc::VideoSinkWants{});
            gotFirst_ = false;
            isActive_.storeRelaxed(true);
        }
    }

    Q_INVOKABLE void attachTrackFromPointer(quintptr trackPtr) {
        auto* track = reinterpret_cast<webrtc::VideoTrackInterface*>(trackPtr);
        attachTrack(track);
    }

    Q_INVOKABLE void detachTrack() {
        QMutexLocker lk(&mx_);
        if (track_) {
            isActive_.storeRelaxed(false);
            track_->RemoveSink(raw_.get());
            track_ = nullptr;
        }
    }

Q_SIGNALS:
    void firstFrameArrived();
    void videoSinkChanged();

private:
    struct PoolSlot {
        QByteArray data;            // ARGB 픽셀 버퍼
        int w = 0;
        int h = 0;
        int stride = 0;
        qint64 ts_us = 0;           // µs
        QAtomicInteger<bool> inUse{false};
    };

    // QImage가 해제될 때 호출되는 cleanup에서 사용할 홀더
    struct ImageHold {
        PoolSlot* slot = nullptr;
    };

    static void imageCleanup(void* info) {
        // QImage/QVideoFrame가 더 이상 이 버퍼를 참조하지 않을 때 호출됨
        auto* hold = static_cast<ImageHold*>(info);
        if (hold && hold->slot) {
            hold->slot->inUse.storeRelaxed(false);
        }
        delete hold; // 홀더 해제
    }

private:
    QMutex mx_;
    QPointer<QVideoSink> sink_;
    rtc::scoped_refptr<webrtc::VideoTrackInterface> track_;
    std::unique_ptr<rclass::RawVideoSink> raw_;
    std::array<PoolSlot, POOL_SIZE> pool_;

    bool gotFirst_ = false;
    QAtomicInteger<bool> isActive_{false};
};
