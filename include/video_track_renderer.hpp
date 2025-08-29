#pragma once

#include <QObject>
#include <QPointer>
#include <QVideoSink>
#include <QVideoFrame>
#include <QMutex>
#include <QMetaObject> // For invokeMethod
#include "log.hpp"

// control raw sink
#include "raw_frame.hpp"

// WebRTC
#include <api/media_stream_interface.h>

/**
 * @brief Qt6 렌더러: RawVideoSink와 QVideoSink를 연결
 */
class VideoTrackRenderer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVideoSink* videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)

public:
    explicit VideoTrackRenderer(webrtc::VideoTrackInterface *track = nullptr,
                                QObject *parent = nullptr)
        : QObject(parent), track_(track)
    {
        using namespace rclass;

        RequestARGBBuffer req = [this](int w, int h, int64_t ts) -> ARGBView
        {
            QMutexLocker lk(&mx_);
            const int stride = w * 4;
            const int need = stride * h;
            if (argb_.size() < static_cast<size_t>(need))
                argb_.resize(need);
            return rclass::ARGBView{
                reinterpret_cast<uint8_t *>(argb_.data()),
                stride, w, h, ts};
        };

        ARGBReadyCallback on = [this](const rclass::ARGBView &v)
        {
            QPointer<QVideoSink> sinkCopy;
            {
                QMutexLocker lk(&mx_);
                if (!sink_ || !v)
                    return;
                sinkCopy = sink_;

                if (!gotFirst_)
                {
                    gotFirst_ = true;
                    QMetaObject::invokeMethod(this, [this]
                                              { Q_EMIT firstFrameArrived(); }, Qt::QueuedConnection);
                }
            }

            QImage img(v.data, v.w, v.h, v.stride, QImage::Format_ARGB32);
            QVideoFrame frame(img);
            if(sinkCopy)
                sinkCopy->setVideoFrame(frame);
        };

        raw_ = std::make_unique<rclass::RawVideoSink>(std::move(req), std::move(on));
        if (track_)
            attachTrack(track); // raw pointer 넘겨줌
    }

    ~VideoTrackRenderer() override { detachTrack(); }

    QVideoSink* videoSink() {
        QMutexLocker lk(&mx_);
        return sink_;
    }

    void setVideoSink(QVideoSink *sink)
    {
        QMutexLocker lk(&mx_);
        if (sink_ == sink)
            return;
        sink_ = sink;
        Q_EMIT videoSinkChanged();
    }

    Q_INVOKABLE void attachTrack(webrtc::VideoTrackInterface *track)
    {
        QMutexLocker lk(&mx_);
        if (track_ == track)
            return;
        if (track_)
            track_->RemoveSink(raw_.get());
        track_ = track; // scoped_refptr 이므로 refcount 증가
        if (track_)
        {
            track_->AddOrUpdateSink(raw_.get(), rtc::VideoSinkWants{});
            gotFirst_ = false;
        }
    }

    Q_INVOKABLE void attachTrackFromPointer(qint64 trackPtr)
    {
        auto* track = reinterpret_cast<webrtc::VideoTrackInterface*>(trackPtr);
        attachTrack(track);
    }

    Q_INVOKABLE void detachTrack()
    {
        QMutexLocker lk(&mx_);
        if (track_)
        {
            track_->RemoveSink(raw_.get());
            track_ = nullptr; // Release 자동 호출
        }
    }

Q_SIGNALS:
    void firstFrameArrived();
    void videoSinkChanged();

private:
    QMutex mx_;
    QPointer<QVideoSink> sink_;
    rtc::scoped_refptr<webrtc::VideoTrackInterface> track_; // scoped_refptr로 내부 수명 보장
    std::unique_ptr<rclass::RawVideoSink> raw_;

    QByteArray argb_;
    bool gotFirst_ = false;
};
