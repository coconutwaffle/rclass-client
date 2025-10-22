#pragma once

#include <QObject>
#include <QPointer>
#include <QVideoSink>
#include <QVideoFrame>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QMetaObject>
#include <QByteArray>
#include <QtConcurrent/QtConcurrent>
#include <memory>

// control raw sink
#include "raw_frame.hpp"
#include "log.hpp"

// WebRTC
#include <api/media_stream_interface.h>
#include <rtc_base/ref_counted_object.h>

class VideoTrackRenderer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVideoSink* videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)

public:
    explicit VideoTrackRenderer(webrtc::VideoTrackInterface *track = nullptr,
                                QObject *parent = nullptr)
        : QObject(parent)
    {
        LOGF("VideoTrackRenderer::Constructor", "this=%p", this);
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
            bool emitFirst = false;
            {
                QMutexLocker lk(&mx_);
                if (!sink_ || !v) return;
                sinkCopy = sink_;

                if (!gotFirst_) {
                    gotFirst_ = true;
                    emitFirst = true;
                }
            }

            if (emitFirst) {
                QMetaObject::invokeMethod(this, [this]{
                    Q_EMIT firstFrameArrived();
                }, Qt::QueuedConnection);
            }

            const QImage img(v.data, v.w, v.h, v.stride, QImage::Format_ARGB32);
            const QImage copy = img.copy();

            QVideoFrame frame(copy);
            QMetaObject::invokeMethod(this, [sinkCopy, frame]() mutable {
                if (sinkCopy) sinkCopy->setVideoFrame(frame);
            }, Qt::QueuedConnection);
        };

        raw_ = std::make_shared<rclass::RawVideoSink>(std::move(req), std::move(on));

        if (track) attachTrack(track);
        LOGF("VideoTrackRenderer::Constructor", "this=%p, finished", this);
    }

    QVideoSink* videoSink() {
        QMutexLocker lk(&mx_);
        return sink_;
    }

    void setVideoSink(QVideoSink *sink)
    {
        LOGF("VideoTrackRenderer::setVideoSink", "this=%p, sink=%p", this, sink);
        {
            QMutexLocker lk(&mx_);
            if (sink_ == sink) return;
            sink_ = sink;
        }
        Q_EMIT videoSinkChanged();
        LOGF("VideoTrackRenderer::setVideoSink", "this=%p, finished", this);
    }

    Q_INVOKABLE void attachTrack(webrtc::VideoTrackInterface *track)
    {
        LOGF("VideoTrackRenderer::attachTrack", "this=%p, new_track=%p", this, track);
        
        rtc::scoped_refptr<webrtc::VideoTrackInterface> old_track;
        std::shared_ptr<rclass::RawVideoSink> sink_to_remove_from = raw_;

        {
            QMutexLocker lk(&mx_);
            if (track_ == track) {
                LOGF("VideoTrackRenderer::attachTrack", "this=%p, same track, returning", this);
                return;
            }
            old_track = track_;
            track_ = track;
        }

        // CRITICAL FIX: If there was an old track, detach it ASYNCHRONOUSLY.
        if (old_track) {
            LOGF("VideoTrackRenderer::attachTrack", "this=%p, Posting task to detach old track: %p", this, old_track.get());
            QtConcurrent::run([old_track, sink_to_remove_from, this] {
                LOGF("VideoTrackRenderer::attachTrack(concurrent)", "this=%p, executing RemoveSink for old track %p", this, old_track.get());
                old_track->RemoveSink(sink_to_remove_from.get());
                LOGF("VideoTrackRenderer::attachTrack(concurrent)", "this=%p, RemoveSink for old track finished", this);
            });
        }

        if (track_) {
            LOGF("VideoTrackRenderer::attachTrack", "this=%p, adding new sink to track %p", this, track_.get());
            track_->AddOrUpdateSink(raw_.get(), rtc::VideoSinkWants{});
            gotFirst_ = false;
        }
        LOGF("VideoTrackRenderer::attachTrack", "this=%p, finished", this);
    }

    Q_INVOKABLE void attachTrackFromPointer(qint64 trackPtr)
    {
        LOGF("VideoTrackRenderer::attachTrackFromPointer", "this=%p, trackPtr=%lld", this, trackPtr);
        auto* track = reinterpret_cast<webrtc::VideoTrackInterface*>(trackPtr);
        attachTrack(track);
        LOGF("VideoTrackRenderer::attachTrackFromPointer", "this=%p, finished", this);
    }

    Q_INVOKABLE void cleanupAndDestroy()
    {
        LOGF("VideoTrackRenderer::cleanupAndDestroy", "this=%p, starting", this);
        detachTrack();
    }

    Q_INVOKABLE void detachTrack()
    {
        LOGF("VideoTrackRenderer::detachTrack", "this=%p, starting", this);
        rtc::scoped_refptr<webrtc::VideoTrackInterface> track_to_detach;
        std::shared_ptr<rclass::RawVideoSink> sink_to_remove;
        {
            QMutexLocker lk(&mx_);
            if (!track_) {
                LOGF("VideoTrackRenderer::detachTrack", "this=%p, no track to detach. Deleting now.", this);
                deleteLater();
                return;
            }
            track_to_detach = track_;
            sink_to_remove = raw_;
            track_ = nullptr;
        }

        QPointer<QVideoSink> sinkCopy;
        {
            QMutexLocker lk(&mx_);
            sinkCopy = sink_;
        }
        if (sinkCopy) {
            QMetaObject::invokeMethod(this, [sinkCopy]{
                if (sinkCopy) sinkCopy->setVideoFrame(QVideoFrame());
            }, Qt::QueuedConnection);
        }

        QtConcurrent::run([this, track_to_detach, sink_to_remove] {
            LOGF("VideoTrackRenderer::cleanup(concurrent)", "this=%p, executing RemoveSink for track %p", this, track_to_detach.get());
            track_to_detach->RemoveSink(sink_to_remove.get());
            LOGF("VideoTrackRenderer::cleanup(concurrent)", "this=%p, RemoveSink finished. Posting deleteLater.", this);
            
            QMetaObject::invokeMethod(this, "deleteLater", Qt::QueuedConnection);
        });

        LOGF("VideoTrackRenderer::detachTrack", "this=%p, finished (cleanup task posted)", this);
    }

Q_SIGNALS:
    void firstFrameArrived();
    void videoSinkChanged();

private:
    QMutex mx_;
    QPointer<QVideoSink> sink_;
    rtc::scoped_refptr<webrtc::VideoTrackInterface> track_;
    std::shared_ptr<rclass::RawVideoSink> raw_;

    QByteArray argb_;
    bool gotFirst_ = false;
};