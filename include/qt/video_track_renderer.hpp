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
#include <QTimer>

#include "qt/raw_frame.hpp"
#include <api/media_stream_interface.h>
#include <log.hpp>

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
    static constexpr int POOL_SIZE = 12;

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
            stats_.frames_in.fetchAndAddRelaxed(1);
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
                stats_.pool_full_drops.fetchAndAddRelaxed(1);
                qWarning() << "VideoTrackRenderer: pool full -> dropping frame";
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

            int now = inUseCount_.loadRelaxed();
            int peak = stats_.occupancy_peak.loadRelaxed();
            if (now > peak) stats_.occupancy_peak.storeRelaxed(now);

            stats_.frames_granted.fetchAndAddRelaxed(1);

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
                stats_.not_ours_drops.fetchAndAddRelaxed(1);
                return;
            }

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

                    // QImage → QVideoFrame (복사 없음, 래퍼)
                    QVideoFrame frame(img);
#if (QT_VERSION >= QT_VERSION_CHECK(6, 5, 0))
                    // QVideoFrame 타임스탬프는 ns 기대. RawVideoSink는 us를 넘기므로 *1000.
                    frame.setStartTime(ts_us * 1000);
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
#if defined(CONTROL_DEBUG)
        auto timer = new QTimer(this);
        timer->setInterval(2000);
        struct Last {
            quint64 in=0, granted=0, queued=0, presented=0;
            quint64 drop_pool=0, drop_not_ours=0, drop_inactive=0, drop_nullsink=0, reclaimed=0;
        } *last = new Last{};
        connect(timer, &QTimer::timeout, this, [this, last]{
            auto diff = [&](quint64 cur, quint64 &prev){ quint64 d = cur - prev; prev = cur; return d; };
            quint64 in  = stats_.frames_in.loadRelaxed();
            quint64 gr  = stats_.frames_granted.loadRelaxed();
            quint64 qd  = stats_.frames_queued.loadRelaxed();
            quint64 ps  = stats_.frames_presented.loadRelaxed();
            quint64 dp  = stats_.pool_full_drops.loadRelaxed();
            quint64 dno = stats_.not_ours_drops.loadRelaxed();
            quint64 dia = stats_.inactive_drops.loadRelaxed();
            quint64 dns = stats_.nullsink_drops.loadRelaxed();
            quint64 rc  = stats_.cleanup_reclaims.loadRelaxed();

            qInfo().noquote() << QStringLiteral(
                "VTR[%1] 1s: in=%2, grant=%3, queue=%4, present=%5 | "
                "drop(pool)=%6, drop(not_ours)=%7, drop(inactive)=%8, drop(nullsink)=%9 | "
                "reclaim=%10 | inUse=%11/%12 peak=%13")
                .arg((quintptr)this, 0, 16)
                .arg(diff(in,  last->in))
                .arg(diff(gr,  last->granted))
                .arg(diff(qd,  last->queued))
                .arg(diff(ps,  last->presented))
                .arg(diff(dp,  last->drop_pool))
                .arg(diff(dno, last->drop_not_ours))
                .arg(diff(dia, last->drop_inactive))
                .arg(diff(dns, last->drop_nullsink))
                .arg(diff(rc,  last->reclaimed))
                .arg(inUseCount_.loadRelaxed())
                .arg(POOL_SIZE)
                .arg(stats_.occupancy_peak.loadRelaxed());
        });
        timer->start();
#endif
    }

    ~VideoTrackRenderer() override {
        qDebug() << "VideoTrackRenderer: Destructor for" << this;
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
        rtc::scoped_refptr<webrtc::VideoTrackInterface> old_track;
        rtc::scoped_refptr<webrtc::VideoTrackInterface> new_track(track);

        {
            QMutexLocker lk(&mx_);
            if (track_ == new_track)
                return;
            
            old_track = track_;
            track_ = new_track;

            if (new_track) {
                gotFirst_ = false;
                isActive_.storeRelaxed(true);
            }
        }

        auto raw_sink = raw_.get();

        if (old_track && raw_sink) {
            old_track->RemoveSink(raw_sink);
        }
        
        if (new_track && raw_sink) {
            new_track->AddOrUpdateSink(raw_sink, rtc::VideoSinkWants{});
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

Q_SIGNALS:
    void firstFrameArrived();
    void videoSinkChanged();

private:
    void detachTrack_raw() {
        qDebug() << "detachTrack_raw start";
        rtc::scoped_refptr<webrtc::VideoTrackInterface> track_to_remove;
        {
            QMutexLocker lk(&mx_);
            track_to_remove = track_;
            track_ = nullptr;
        }

        if (track_to_remove) {
            auto raw_sink = raw_.get();
            if (raw_sink) {
                qDebug() << "call track_->RemoveSink(raw_sink)";
                track_to_remove->RemoveSink(raw_sink);
            }
        }
        qDebug() << "detachTrack_raw end";
    }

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
        VideoTrackRenderer* renderer = nullptr;
    };

    static void imageCleanup(void* info) {
        // QImage/QVideoFrame가 더 이상 이 버퍼를 참조하지 않을 때 호출됨
        auto* hold = static_cast<ImageHold*>(info);
        if (hold && hold->slot && hold->renderer) {
            // qDebug() << "VideoTrackRenderer: Reclaiming buffer"
            //          << reinterpret_cast<const uchar*>(hold->slot->data.constData())
            //          << "for renderer" << hold->renderer;

            hold->slot->inUse.storeRelaxed(false);
            const int prevCount = hold->renderer->inUseCount_.fetchAndSubRelaxed(1);
            hold->renderer->stats_.cleanup_reclaims.fetchAndAddRelaxed(1);

            if (hold->renderer->isDying_.loadRelaxed() && prevCount == 1) {
                qDebug() << "VideoTrackRenderer: Last buffer reclaimed, deleting later" << hold->renderer;
                QMetaObject::invokeMethod(hold->renderer, "deleteLater", Qt::QueuedConnection);
            }
        }
        delete hold; // 홀더 해제
    }

    struct Stats {
        QAtomicInteger<quint64> frames_in{0};
        QAtomicInteger<quint64> frames_granted{0};     // 풀 슬롯을 받아 변환됨
        QAtomicInteger<quint64> frames_queued{0};      // GUI로 invoke되어 setVideoFrame 시도
        QAtomicInteger<quint64> frames_presented{0};   // 실제 sink로 들어간 수 (setVideoFrame 호출수)

        QAtomicInteger<quint64> pool_full_drops{0};    // req 단계에서 풀 고갈
        QAtomicInteger<quint64> not_ours_drops{0};     // on_ready에서 "우리 슬롯 아님"
        QAtomicInteger<quint64> inactive_drops{0};     // isActive_==false로 드롭
        QAtomicInteger<quint64> nullsink_drops{0};     // sink_==nullptr로 드롭

        QAtomicInteger<quint64> cleanup_reclaims{0};   // imageCleanup 호출수
        QAtomicInteger<int>     occupancy_peak{0};     // 관측된 최대 동시 점유
    };

private:
    Stats stats_;
    QMutex mx_;
    QPointer<QVideoSink> sink_;
    rtc::scoped_refptr<webrtc::VideoTrackInterface> track_;
    std::unique_ptr<rclass::RawVideoSink> raw_;
    std::array<PoolSlot, POOL_SIZE> pool_;

    bool gotFirst_ = false;
    QAtomicInteger<bool> isActive_{false};
    QAtomicInteger<bool> isDying_{false};
    QAtomicInteger<int> inUseCount_{0};
};
