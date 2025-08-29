#include "qml_room_client.hpp"
#include "room_worker.hpp"
#include "video_track_renderer.hpp"
#include <QThread>
#include <QMetaObject>
#include <api/media_stream_interface.h>

QmlRoomClient::QmlRoomClient(QObject* parent) : QObject(parent) {
    
    worker_ = new RoomWorker(QString::fromUtf8("https://test.coconutwaffle.org:7000"));
    thread_ = new MtaThread();
    worker_->moveToThread(thread_);
    connect(thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_->start();

    // Worker → QML 리레이
    connect(worker_, &RoomWorker::transportStateChanged, this, &QmlRoomClient::transportStateChanged);
    connect(worker_, &RoomWorker::chatReceived, this, &QmlRoomClient::chatReceived);
    connect(worker_, &RoomWorker::groupCreated, this, &QmlRoomClient::groupCreated);
    connect(worker_, &RoomWorker::groupEdited, this, &QmlRoomClient::groupEdited);
    connect(worker_, &RoomWorker::groupDeleted, this, &QmlRoomClient::groupDeleted);
    connect(worker_, &RoomWorker::produced, this, &QmlRoomClient::produced);
    connect(worker_, &RoomWorker::videoTrackReady, this, [this](QString producerId, QString consumerId, void* trackPtr){
        Q_EMIT consumed(producerId, consumerId, reinterpret_cast<qint64>(trackPtr));
    });
    connect(worker_, &RoomWorker::localVideoReady, this, [this](void* trackPtr){
        Q_EMIT localVideoReady(reinterpret_cast<qint64>(trackPtr));
    });
    connect(worker_, &RoomWorker::devicesRefreshed, this, [this](QVariantList videoDevices, QVariantList audioDevices){
        videoDevices_ = videoDevices;
        audioDevices_ = audioDevices;
        Q_EMIT videoDevicesChanged();
        Q_EMIT audioDevicesChanged();
    });
    connect(worker_, &RoomWorker::publishingStarted, this, [this]{ setPublishing(true); });
    connect(worker_, &RoomWorker::publishingStopped, this, [this]{ setPublishing(false); });
    connect(worker_, &RoomWorker::chatSent, this, &QmlRoomClient::chatSent);
    connect(worker_, &RoomWorker::chatHist, this, &QmlRoomClient::chatHist);
    connect(worker_, &RoomWorker::onlineUsersGot, this, &QmlRoomClient::onlineUsersGot);
    connect(worker_, &RoomWorker::errorOccurred, this, &QmlRoomClient::errorOccurred);

    connect(worker_, &RoomWorker::groupsGot, this, [this](QJsonArray groups){
        if (groups_ != groups) {
            groups_ = groups;
            Q_EMIT groupsChanged();
        }
    });
    connect(worker_, &RoomWorker::groupCreated, this, [this](QJsonObject groupData){
        groups_.append(groupData);
        Q_EMIT groupsChanged();
    });
    connect(worker_, &RoomWorker::groupEdited, this, [this](QJsonObject groupData){
        const int id_to_edit = groupData["groupId"].toInt();
        for (int i = 0; i < groups_.size(); ++i) {
            if (groups_[i].toObject()["groupId"].toInt() == id_to_edit) {
                groups_[i] = groupData;
                Q_EMIT groupsChanged();
                return;
            }
        }
    });
    connect(worker_, &RoomWorker::groupDeleted, this, [this](int groupId){
        for (int i = 0; i < groups_.size(); ++i) {
            if (groups_[i].toObject()["groupId"].toInt() == groupId) {
                groups_.removeAt(i);
                Q_EMIT groupsChanged();
                return;
            }
        }
    });

    connect(worker_, &RoomWorker::joined, this, [this](QString r, QString u){
        joined_ = true; roomId_ = r; userId_ = u;
        Q_EMIT joinedChanged(); Q_EMIT roomIdChanged(); Q_EMIT userIdChanged();
    });
    connect(worker_, &RoomWorker::left, this, [this](){
        joined_ = false; roomId_.clear(); userId_.clear();
        Q_EMIT joinedChanged(); Q_EMIT roomIdChanged(); Q_EMIT userIdChanged();
    });

    bool ok;
    QMetaObject::invokeMethod(
    worker_, "initialize", Qt::BlockingQueuedConnection,
    Q_RETURN_ARG(bool, ok)
  );
}

QmlRoomClient::~QmlRoomClient() {
    if (thread_) {
        QMetaObject::invokeMethod(worker_, "leave", Qt::QueuedConnection);
        thread_->quit();
        thread_->wait();
    }
}

void QmlRoomClient::join(const QString& r, const QString& u) {
    QMetaObject::invokeMethod(worker_, "join", Qt::QueuedConnection,
                              Q_ARG(QString, r), Q_ARG(QString, u), Q_ARG(int, 8000));
}
void QmlRoomClient::leave() {
    QMetaObject::invokeMethod(worker_, "leave", Qt::QueuedConnection, Q_ARG(int, 4000));
}
void QmlRoomClient::startLocalVideo(int deviceIndex) {
    QMetaObject::invokeMethod(worker_, "startLocalVideo", Qt::QueuedConnection,
                              Q_ARG(int, deviceIndex), Q_ARG(int, 8000));
}
void QmlRoomClient::stopProducing(const QString& id) {
    QMetaObject::invokeMethod(worker_, "stopProducing", Qt::QueuedConnection, Q_ARG(QString, id));
}
void QmlRoomClient::consumeVideo(const QString& pid, const QString& kind) {
    QMetaObject::invokeMethod(worker_, "consumeVideo", Qt::QueuedConnection,
                              Q_ARG(QString, pid), Q_ARG(QString, kind), Q_ARG(int, 8000));
}
void QmlRoomClient::closeConsumer(const QString& cid) {
    QMetaObject::invokeMethod(worker_, "closeConsumer", Qt::QueuedConnection, Q_ARG(QString, cid));
}
void QmlRoomClient::chatSend(const QString& msg, const QString& mode, const QJsonArray& sendTo, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "chatSend", Qt::QueuedConnection,
                              Q_ARG(QString, msg), Q_ARG(QString, mode), Q_ARG(QJsonArray, sendTo), Q_ARG(int, timeoutMs));
}

void QmlRoomClient::refreshGroups() {
    QMetaObject::invokeMethod(worker_, "getGroups", Qt::QueuedConnection, Q_ARG(int, 8000));
}
void QmlRoomClient::refreshOnline() {
    QMetaObject::invokeMethod(worker_, "getOnlineUsers", Qt::QueuedConnection, Q_ARG(int, 8000));
}

void QmlRoomClient::refreshDevices() {
    QMetaObject::invokeMethod(worker_, "refreshDevices", Qt::QueuedConnection);
}

void QmlRoomClient::startPublishing(const QVariantMap& videoDevice, const QVariantMap& audioDevice) {
    int videoIndex = videoDevice.value("index", -1).toInt();
    bool isOpencv = videoDevice.value("isOpencv", false).toBool();
    int audioIndex = audioDevice.value("index", -1).toInt();
    QMetaObject::invokeMethod(worker_, "startPublishing", Qt::QueuedConnection,
                              Q_ARG(int, videoIndex), Q_ARG(bool, isOpencv), Q_ARG(int, audioIndex));
}

void QmlRoomClient::stopPublishing() {
    QMetaObject::invokeMethod(worker_, "stopPublishing", Qt::QueuedConnection);
}

void QmlRoomClient::setPublishing(bool publishing) {
    if (publishing_ == publishing)
        return;
    publishing_ = publishing;
    Q_EMIT publishingChanged();
}
