// qml_local_track_manager.hpp
#pragma once
#include <QObject>
#include <QStringList>
#include "LocalTrackManager.hpp"

class QmlLocalTrackManager : public QObject {
    Q_OBJECT
public:
    explicit QmlLocalTrackManager(QObject* parent=nullptr)
        : QObject(parent), core(std::make_unique<LocalTrackManager>()) {}

    Q_INVOKABLE QStringList listAudioDevices() {
        QStringList out;
        for (auto& s : core->ListDevices(LocalTrackManager::TrackType::Audio))
            out << QString::fromStdString(s);
        return out;
    }
    Q_INVOKABLE QStringList listVideoDevices() {
        QStringList out;
        for (auto& s : core->ListDevices(LocalTrackManager::TrackType::Video))
            out << QString::fromStdString(s);
        return out;
    }
    Q_INVOKABLE QStringList listOpenCvVideoDevices() {
        QStringList out;
        for (auto& s : core->ListDevices(LocalTrackManager::TrackType::VideoOpenCV))
            out << QString::fromStdString(s);
        return out;
    }

    // index는 QML에서 선택된 목록 인덱스 그대로 전달
    Q_INVOKABLE QObject* getVideoTrackRenderer(int index) {
        auto track = core->GetTrack(LocalTrackManager::TrackType::Video, index);
        if (!track) return nullptr;
        // webrtc::VideoTrackInterface*로 캐스팅하여 renderer에 연결
        auto* vtrack = static_cast<webrtc::VideoTrackInterface*>(track.get());
        auto* renderer = new VideoTrackRenderer(vtrack, this);
        return renderer; // QML에서 renderer.setVideoSink(videoOutput.videoSink)
    }

private:
    std::unique_ptr<LocalTrackManager> core;
};
