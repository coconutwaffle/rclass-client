#include "qt/qml_room_client.hpp"
#include "qt/room_worker.hpp"
#include "qt/video_track_renderer.hpp"
#include <QThread>
#include <QMetaObject>
#include <api/media_stream_interface.h>
#include <log.hpp>

QmlRoomClient::QmlRoomClient(QObject* parent) : QObject(parent) {
    
    worker_ = new RoomWorker(QString::fromUtf8("https://test.coconutwaffle.org:7000"));
    thread_ = new MtaThread();
    worker_->moveToThread(thread_);
    connect(thread_, &QThread::finished, worker_, &QObject::deleteLater);

    // Worker → QML 리레이
    connect(worker_, &RoomWorker::transportStateChanged, this, &QmlRoomClient::transportStateChanged);
    connect(worker_, &RoomWorker::chatReceived, this, &QmlRoomClient::chatReceived);
    connect(worker_, &RoomWorker::produced, this, &QmlRoomClient::produced);
    connect(worker_, &RoomWorker::localVideotrackReady, this, [this](void* trackPtr){
        Q_EMIT localVideotrackReady(reinterpret_cast<qint64>(trackPtr));
    });
    connect(worker_, &RoomWorker::remoteVideoTrackReady, this, [this](QString producerId, void* trackPtr){
        LOGI("qml_room_client.cpp", "producerId" << producerId.toStdString());
        Q_EMIT consumed(producerId, reinterpret_cast<qint64>(trackPtr));
    });
    connect(worker_, &RoomWorker::remoteAudioTrackReady, this, [this](QString producerId, void* trackPtr){
        LOGI("qml_room_client.cpp", "producerId" << producerId.toStdString());
        Q_EMIT consumed(producerId, reinterpret_cast<qint64>(trackPtr));
    });
    connect(worker_, &RoomWorker::devicesRefreshed, this, [this](QVariantList Devices, int type){
        //type  0: webrtc, 1: opencvcam, 2: window, 3: monitor, 4: audio
        if(type == 0)
        {
            webCamlist_ = Devices;
            Q_EMIT webCamlistChanged();
        } else if(type == 1) {
            openCvCamlist_ = Devices;
            Q_EMIT openCvCamlistChanged();
        } else if(type == 2) {
            windowlist_ = Devices;
            Q_EMIT windowlistChanged();
        } else if(type == 3) {
            monitorlist_ = Devices;
            Q_EMIT monitorlistChanged();
        } else if(type == 4) {
            audioDevices_ = Devices;
            Q_EMIT audioDevicesChanged();
        }
    });
    connect(worker_, &RoomWorker::publishingStarted, this, [this]{ setPublishing(true); });
    connect(worker_, &RoomWorker::publishingStopped, this, [this]{ setPublishing(false); });
    connect(worker_, &RoomWorker::chatSent, this, &QmlRoomClient::chatSent);
    connect(worker_, &RoomWorker::chatHist, this, &QmlRoomClient::chatHist);
    connect(worker_, &RoomWorker::onlineUsersGot, this, &QmlRoomClient::onlineUsersGot);
    connect(worker_, &RoomWorker::errorCode, this, [this](const QJsonObject& err){
        // 예: { from, func, what, code }
        const QString from = err.value("from").toString();
        const QString func = err.value("func").toString();
        const QString what = err.value("what").toString();
        const int code = err.value("code").toInt();
        setLastError(QStringLiteral("%1::%2 [%3]: %4").arg(from, func).arg(code).arg(what));

        // join() 중 터진 에러라면 joining 해제
        if (joining_) setJoining(false);
    });
    
    connect(&backupTimer, &QTimer::timeout, this, [this]() {
        QMetaObject::invokeMethod(worker_, "logBackup", Qt::QueuedConnection, Q_ARG(int, 8000));
    });
    connect(worker_, &RoomWorker::lessonStarted, this, [this](const uint64_t){
        backupTimer.start(8000);
    });
    connect(worker_, &RoomWorker::lessonEnded, this, [this](const uint64_t, const uint64_t){
        backupTimer.stop();
    });

    connect(worker_, &RoomWorker::groupsGot, this, [this](QJsonArray groups){
        Q_EMIT groupsReset(groups);
    });
    connect(worker_, &RoomWorker::groupCreated, this, [this](QJsonObject groupData){
        Q_EMIT groupCreated(groupData.toVariantMap());
    });
    connect(worker_, &RoomWorker::groupEdited, this, [this](QJsonObject groupData){
        Q_EMIT groupEdited(groupData.toVariantMap());
    });
    connect(worker_, &RoomWorker::groupDeleted, this, [this](int groupId){
        Q_EMIT groupDeleted(groupId);
    });

    connect(worker_, &RoomWorker::loggedIn, this, [this](QString id){
        setLoggedIn(true);
        setLoggingIn(false);
        setLastError(QString());
        setLoggedInID(id);
    });
    connect(worker_, &RoomWorker::joined, this, [this](QString r, QString u, bool isCreator){
        setJoined(true);
        roomId_ = r; userId_ = u;
        setJoining(false);
        setLastError(QString());
        setCreator(isCreator);
        Q_EMIT roomIdChanged();
        Q_EMIT userIdChanged();
        LOGI("QML joined",
            "room: " << r.toStdString()
                    << " id: " << u.toStdString()
                    << " creator: " << (isCreator ? "true" : "false"));
    });
    connect(worker_, &RoomWorker::left, this, [this](){
        setJoined(false);
        roomId_.clear(); userId_.clear();
        setJoining(false);
        setCreator(false);
        Q_EMIT roomIdChanged();
        Q_EMIT userIdChanged();
    });
    connect(worker_, &RoomWorker::attendanceChecked, this, [this](const QJsonObject& res){
        setAttendanceResult(res);
    });
    connect(worker_, &RoomWorker::myAttendanceGot, this, [this](const QJsonObject& res){
        Q_EMIT myAttendanceGot(res);
    });
    connect(worker_, &RoomWorker::attendanceUpdated, this, [this](const QJsonObject& res){
        Q_EMIT attendanceUpdated(res);
    });
    connect(worker_, &RoomWorker::attendanceResultsGot, this, [this](const QJsonObject& res){
        Q_EMIT attendanceResultsGot(res);
    });
    connect(worker_, &RoomWorker::listRoomsGot, this, [this](const QJsonObject& res){
        Q_EMIT listRoomsGot(res);
    });
    connect(worker_, &RoomWorker::classEvent, this,
            [this](QString id, QString action, QJsonObject data) {
                QJsonObject obj;
                obj["class_id"] = id;
                obj["action"] = action;
                obj["data"] = data;
                obj["class_name"] = data.value("class_name").toString();
                LOGI("QmlRoomClient::classEvent", "class_id: " << id.toStdString() << ", action: " << action.toStdString() << 
            "data: " << QJsonDocument(data).toJson(QJsonDocument::Compact).toStdString());
                classModel_->upsert(obj);
            });

    connect(worker_, &RoomWorker::classTimeEvent, this,
            [this](QString id, QString action, QJsonObject data) {
                QJsonObject obj;
                obj["class_id"] = id;
                obj["action"] = action;
                obj["data"] = data;
                LOGI("QmlRoomClient::classTimeEvent", "class_id: " << id.toStdString() << ", action: " << action.toStdString());
                classTimeModel_->upsert(obj);
            });
    connect(worker_, &RoomWorker::classesGot,
            this, [this](QJsonArray classes){
                classModel_->reset(classes);
            });
    connect(worker_, &RoomWorker::classTimesGot,
            this, [this](QJsonArray times){
                classTimeModel_->reset(times);
            });

    connect(worker_, &RoomWorker::groupPublished, this,
        [this](int groupId, QString vpId, void* vtrack, QString apId, void* atrack) {
            QVariantMap g;
            g["groupId"]  = groupId;
            g["video_id"] = vpId;
            g["audio_id"] = apId;
            g["clientId"] = this->userId_;
            g["isLocal"]  = true;
            Q_EMIT groupCreated(g);
        });

    connect(worker_, &RoomWorker::groupStoped, this,
        [this](int groupId) {
            Q_EMIT groupDeleted(groupId);
        });

    thread_->start();

    bool ok;
    QMetaObject::invokeMethod(
    worker_, "initialize", Qt::BlockingQueuedConnection,
    Q_RETURN_ARG(bool, ok)
  );
}

QmlRoomClient::~QmlRoomClient() {
    if (thread_) {
        backupTimer.stop();
        QMetaObject::invokeMethod(worker_, "leave", Qt::QueuedConnection);
        thread_->quit();
        thread_->wait();
    }
}

void QmlRoomClient::login(const QString& id, const QString& pwd) {
    if(loggingIn_) return;
    setLastError(QString());
    setLoggingIn(true);
    QMetaObject::invokeMethod(worker_, "login", Qt::QueuedConnection,
                              Q_ARG(QString, id), Q_ARG(QString, pwd), Q_ARG(int, 8000));
}
void QmlRoomClient::join(const QString& r, const QString& u) {
    if (joining_) return;
    setLastError(QString());
    setJoining(true);
    QMetaObject::invokeMethod(worker_, "join", Qt::QueuedConnection,
                              Q_ARG(QString, r), Q_ARG(QString, u), Q_ARG(int, 8000));
}
void QmlRoomClient::leave() {
    QMetaObject::invokeMethod(worker_, "leave", Qt::QueuedConnection, Q_ARG(int, 4000));
}
void QmlRoomClient::consumeVideo(const QString& pid, const QString& kind) {
    QMetaObject::invokeMethod(worker_, "consumeVideo", Qt::QueuedConnection,
                              Q_ARG(QString, pid), Q_ARG(QString, kind), Q_ARG(int, 8000));
}
void QmlRoomClient::consumeAudio(const QString& aid, const QString& kind) {
    QMetaObject::invokeMethod(worker_, "consumeAudio", Qt::QueuedConnection,
                              Q_ARG(QString, aid), Q_ARG(QString, kind), Q_ARG(int, 8000));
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


void QmlRoomClient::lessonStart(){
    QMetaObject::invokeMethod(worker_, "lessonStart", Qt::QueuedConnection);
}
void QmlRoomClient::lessonEnd(){
    QMetaObject::invokeMethod(worker_, "lessonEnd", Qt::QueuedConnection);
}

QString QmlRoomClient::lessonState() {
    QString state{"invoke failed"}; // 기본값
    
    try {
        bool ok = QMetaObject::invokeMethod(
            worker_,
            "lessonState",
            Qt::BlockingQueuedConnection,
            Q_RETURN_ARG(QString, state),
            Q_ARG(int, 2000)   // timeoutMs 전달
        );

        if (!ok) {
            return QStringLiteral("invoke failed");
        }
    }
    catch (const std::exception &e) {
        LOGE("QML client", "lessonState exception: " << e.what());
        return QStringLiteral("exception");
    }

    return state;
}
// --- Class ---
void QmlRoomClient::createClass(const QString& classId, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "createClass", Qt::QueuedConnection,
                              Q_ARG(QString, classId), Q_ARG(int, timeoutMs));
}

void QmlRoomClient::deleteClass(const QString& classId, bool hard, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "deleteClass", Qt::QueuedConnection,
                              Q_ARG(QString, classId), Q_ARG(bool, hard), Q_ARG(int, timeoutMs));
}

void QmlRoomClient::editClass(const QString& classId, const QJsonObject& updates, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "editClass", Qt::QueuedConnection,
                              Q_ARG(QString, classId), Q_ARG(QJsonObject, updates), Q_ARG(int, timeoutMs));
}

void QmlRoomClient::listClasses(int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "listClasses", Qt::QueuedConnection,
                              Q_ARG(bool, false), Q_ARG(int, timeoutMs));
}

// --- ClassTime ---
void QmlRoomClient::addClassTime(const QString& classId,
                                 const QString& startWeekday,
                                 const QString& startTime,
                                 const QString& endWeekday,
                                 const QString& endTime,
                                 const QString& timezone,
                                 int earlyOpenWindow,
                                 int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "addClassTime", Qt::QueuedConnection,
                              Q_ARG(QString, classId),
                              Q_ARG(QString, startWeekday),
                              Q_ARG(QString, startTime),
                              Q_ARG(QString, endWeekday),
                              Q_ARG(QString, endTime),
                              Q_ARG(QString, timezone),
                              Q_ARG(int, earlyOpenWindow),
                              Q_ARG(int, timeoutMs));
}

void QmlRoomClient::editClassTime(QString lessonTimeId, const QJsonObject& updates, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "editClassTime", Qt::QueuedConnection,
                              Q_ARG(QString, lessonTimeId),
                              Q_ARG(QJsonObject, updates),
                              Q_ARG(int, timeoutMs));
}

void QmlRoomClient::deleteClassTime(QString lessonTimeId, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "deleteClassTime", Qt::QueuedConnection,
                              Q_ARG(QString, lessonTimeId),
                              Q_ARG(int, timeoutMs));
}

void QmlRoomClient::listClassTime(const QString& classId, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "listClassTime", Qt::QueuedConnection,
                              Q_ARG(QString, classId),
                              Q_ARG(int, timeoutMs));
}

void QmlRoomClient::startGroupPublishing(const int videoIndex, const int type, int audioIndex){
        QMetaObject::invokeMethod(worker_, "startPublishing", 
        Qt::QueuedConnection,
                              Q_ARG(int, videoIndex),
                              Q_ARG(int, type),
                              Q_ARG(int, audioIndex));

}
void QmlRoomClient::stopGroupPublishing(const int groupId){
    LOGF("QmlRoomClient", "[DELETE] stopGroupPublishing called for groupId: %d", groupId);
    QMetaObject::invokeMethod(worker_, "stopPublishing", 
        Qt::QueuedConnection,
                              Q_ARG(int, groupId));
}
void QmlRoomClient::listRoomsByClass(const const QString& classId,
                            int limit,
                            int offset,
                            int timeoutMs)
{
    QMetaObject::invokeMethod(worker_, "listRoomsByClass", Qt::QueuedConnection,
                              Q_ARG(const QString, classId), 
                              Q_ARG(int, limit), 
                              Q_ARG(int, offset),
                              Q_ARG(int, timeoutMs));
}
void QmlRoomClient::getAttendanceResults(const QString& roomUUID, int timeoutMs){
    QMetaObject::invokeMethod(worker_, "getAttendanceResults", Qt::QueuedConnection,
                              Q_ARG(QString, roomUUID), Q_ARG(int, timeoutMs));
}

void QmlRoomClient::getMyAttendance(int limit, qint64 start, qint64 end, int timeoutMs) {
    QMetaObject::invokeMethod(worker_, "getMyAttendance", Qt::QueuedConnection,
                              Q_ARG(int, limit),
                              Q_ARG(qint64, start),
                              Q_ARG(qint64, end),
                              Q_ARG(int, timeoutMs));
}
void QmlRoomClient::updateAttendanceResult(const QString& roomId,
                                            const QString& attendeeId,
                                            const QString& status,
                                            const QString& reason,
                                            bool guest,
                                            int timeoutMs){
    QMetaObject::invokeMethod(worker_, "updateAttendanceResult", Qt::QueuedConnection,
                              Q_ARG(QString, roomId),
                              Q_ARG(QString, attendeeId),
                              Q_ARG(QString, status),
                              Q_ARG(QString, reason),
                              Q_ARG(bool, guest),
                              Q_ARG(int, timeoutMs));
}

QJsonObject QmlRoomClient::creatAccount(const QString& id, const QString& name, const QString& pwd, int timeoutMs) {
    QJsonObject result;
    QEventLoop loop;

    bool finished = false; // 시그널 도착 여부

    // 성공 시그널 처리
    QObject::connect(worker_, &RoomWorker::accountCreated,
                     [&](const QString& account_id, const QString& account_uuid, const QString& name) {
                         if (finished) return;
                         finished = true;

                         result["ok"] = true;
                         result["account_id"] = account_id;
                         result["account_uuid"] = account_uuid;
                         result["name"] = name;

                         loop.quit();
                     });

    // 에러 시그널 처리
    QObject::connect(worker_, &RoomWorker::errorCode,
                     [&](const QJsonObject& err) {
                         if (finished) return;
                         finished = true;

                         result = err;
                         result["ok"] = false;
                         setLastError(err["what"].toString());

                         loop.quit();
                     });

    // 타임아웃 타이머 설정
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        if (finished) return;
        finished = true;

        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "create_account";
        QString what = QString("Timeout after %1 ms").arg(timeoutMs);
        err["what"] = what;
        err["ok"] = false;
        setLastError(what);

        result = err;
        loop.quit();
    });

    timer.start(timeoutMs);

    // 비동기 호출 시작
    QMetaObject::invokeMethod(worker_, "create_account", Qt::QueuedConnection,
                              Q_ARG(QString, id),
                              Q_ARG(QString, name),
                              Q_ARG(QString, pwd),
                              Q_ARG(int, timeoutMs));

    // 대기 (accountCreated / errorCode / timeout 중 하나 올 때까지)
    loop.exec();

    return result;
}