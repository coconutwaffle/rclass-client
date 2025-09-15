#include "room_worker.hpp"
#include <QJsonDocument>
#include <QThread>
#include <random>
#include "video_track_renderer.hpp" // webrtc VideoTrack → QVideoSink
#include <log.hpp>
RoomWorker::RoomWorker(const QString &baseUrl, QObject *parent)
    : QObject(parent)
{
    LOGI("RoomWorker created in thread %p", QThread::currentThread());
    LOGI("RoomWorker::RoomWorker baseUrl=%s", baseUrl.toStdString().c_str());
    baseUrl_ = std::move(baseUrl);
}
bool RoomWorker::initialize()
{
    Q_ASSERT(QThread::currentThread() == thread());  
    try
    {
        // RoomClient 콜백을 Qt 시그널로 브릿지
        RoomClient::Callbacks cbs;
        cbs.onChatRecved = [this](const RoomClient::ChatMessage& msg)
        {
            QJsonObject qMsg;
            qMsg["seq"] = msg.seq;
            qMsg["msgId"] = QString::fromStdString(msg.msgId);
            qMsg["msg"] = QString::fromStdString(msg.msg);
            qMsg["mode"] = QString::fromStdString(msg.mode);
            qMsg["from"] = QString::fromStdString(msg.from);
            qMsg["send_to"] = QJsonDocument::fromJson(QByteArray::fromStdString(msg.send_to.dump())).array();
            Q_EMIT chatReceived(qMsg);
        };
        cbs.onTransportState = [this](const RoomClient::TransportKind &k, const std::string &s)
        {
            Q_EMIT transportStateChanged(QString::fromStdString(k), QString::fromStdString(s));
        };
        cbs.onGroupCreate = [this](const RoomClient::GroupUpdateData& data)
        {
            QJsonObject qData;
            qData["groupId"] = data.groupId;
            qData["video_id"] = QString::fromStdString(data.video_id);
            qData["audio_id"] = QString::fromStdString(data.audio_id);
            qData["clientId"] = QString::fromStdString(data.clientId);
            std::cout << "onGroupCreate groupId=" << data.groupId << " video_id=" << data.video_id << " audio_id=" << data.audio_id << std::endl;
            Q_EMIT groupCreated(qData);
        };
        cbs.onGroupEdit = [this](const RoomClient::GroupUpdateData& data)
        {
            QJsonObject qData;
            qData["groupId"] = data.groupId;
            qData["video_id"] = QString::fromStdString(data.video_id);
            qData["audio_id"] = QString::fromStdString(data.audio_id);
            qData["clientId"] = QString::fromStdString(data.clientId);
            std::cout << "onGroupEdit groupId=" << data.groupId << " video_id=" << data.video_id << " audio_id=" << data.audio_id << std::endl;
            Q_EMIT groupEdited(qData);
        };
        cbs.onGroupDelete = [this](int groupId)
        {
            std::cout << "onGroupDelete groupId=" << groupId << std::endl;
            Q_EMIT groupDeleted(groupId);
        };
        cbs.onLogCompl = [this](const json& j){
            LOGI("room_worker", "onLogCompl: " << j.dump());
            QJsonObject log;
            log["dummy"] = QString::fromStdString("dummy data");
            //TODO log 해석코드
            Q_EMIT logCompl(log);
        };
        cbs.onLessonStart = [this](const uint64_t start_ts)
        {
            LOGI("room_worker", "lesson start: " << start_ts);
            try
            {
                this->idect_->start();
                Q_EMIT lessonStarted(start_ts);
            }
            catch(const std::exception& e)
            {
                LOGE("room_worker", "lesson start: "<< e.what());
            }
        };
        cbs.onLessonEnd = [this](const uint64_t start_ts, const uint64_t end_ts)
        {
            QMetaObject::invokeMethod(this, "logComplete", Qt::QueuedConnection);
            Q_EMIT lessonEnded(start_ts, end_ts);
        };
        cbs.onAttendanceChecked = [this](const RoomClient::LessonAttendance& log) {
            json j = log;
            QJsonDocument doc = QJsonDocument::fromJson(
                QByteArray::fromStdString(j.dump())
            );
            Q_EMIT attendanceChecked(doc.object());
        };
        core_ = std::make_unique<RoomClient>(baseUrl_.toStdString(), 5000, cbs);
        std::random_device rd;  // 하드웨어 기반 시드
        std::mt19937 gen(rd()); // Mersenne Twister 엔진
        std::uniform_real_distribution<double> dist(0.0, 1.0);
        EyesDetector::Settings cfg;
        cfg.realtime_log = true;
        cfg.pipe_base = cfg.pipe_base + std::to_string(dist(gen));
        cfg.callback = [](const json& ev) {
            std::cout << "[CALLBACK] " << ev.dump() << std::endl;
        };
        idect_ = std::make_shared<EyesDetector>(cfg);
        local_ = std::make_unique<LocalTrackManager>(idect_);
        return true;
    }
    catch (const std::exception &e)
    {
        core_.reset();
        local_.reset();
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("initialize");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
        return false;
    }
}

void RoomWorker::dystroy()
{
    Q_ASSERT(QThread::currentThread() == thread());  
    core_.reset();
    local_.reset();
}
void RoomWorker::login(const QString& id, const QString& pwd, int timeoutMs)
{
    try
    {
        core_->login(id.toStdString(), pwd.toStdString(), timeoutMs);
        Q_EMIT loggedIn(id);
    }
    catch (const std::exception &e)
    {
        LOGE("RoomWorker", "login: " << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("login");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}
void RoomWorker::createRoom(const QString& roomId, int timeoutMs)
{
    try
    {
        core_->createRoom(roomId.toStdString(), timeoutMs);
    }
    catch(const std::exception& e)
    {
        LOGE("RoomWorker", "createRoom: " << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("createRoom");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
    
}


void RoomWorker::lessonStart(int timeoutMs)
{
    try
    {
        core_->lessonStart(timeoutMs);
    }
    catch(const std::exception& e)
    {
        LOGE("RoomWorker", "lessonStart: " << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("lessonStart");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}
void RoomWorker::lessonEnd(int timeoutMs)
{
    try
    {
        core_->lessonEnd(timeoutMs);
    }
    catch(const std::exception& e)
    {
        LOGE("RoomWorker", "lessonEnd: " << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("llessonEnd");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
    
}
void RoomWorker::logBackup(int timeoutMs)
{
    try
    {
        core_->logBackup(idect_->snapshot(), timeoutMs);
    }
    catch(const std::exception& e)
    {
        LOGE("RoomWorker", "logBackup: " << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("logBackup");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
    
}
void RoomWorker::join(QString roomId, QString userId, int timeoutMs)
{
    try
    {
        core_->join(roomId.toStdString(), userId.toStdString(), isCreator, timeoutMs);
        roomId_ = roomId;
        userId_ = userId;
        Q_EMIT joined(roomId_, userId_, isCreator);
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("join");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::leave(int timeoutMs)
{
    try
    {
        core_->leave(timeoutMs);
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("leave");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
    Q_EMIT left();
}


void RoomWorker::consumeVideo(QString producerId, QString kind, int timeoutMs)
{
    LOGI("room_worker", "consumeVideo(" <<producerId.toStdString()<<", "<<kind.toStdString()<< ") called");
    try
    {
        auto consumer = core_->consume(producerId.toStdString(), kind.toStdString(), timeoutMs);
        if (consumer) {
            auto track = consumer->GetTrack();
            if (!track) {
                LOGE("room_worker", "Consumer has no track");
                QJsonObject err;
                err["from"] = QString::fromStdString("RoomWorker");
                err["func"] = QString::fromStdString("consumeVideo");
                err["what"] = QString::fromStdString("Consumer has no track");
                Q_EMIT errorCode(err);
                return;
            }
            Q_EMIT remoteVideoTrackReady(producerId, static_cast<void*>(track));
        } else {
            LOGE("room_worker", "Failed to create consumer");
            QJsonObject err;
            err["from"] = QString::fromStdString("RoomWorker");
            err["func"] = QString::fromStdString("consumeVideo");
            err["what"] = QString::fromStdString("Failed to create consumer");
            Q_EMIT errorCode(err);
        }
    }
    catch (const std::exception &e)
    {
        LOGE("room_worker", e.what());   
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("consumeVideo");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::consumeAudio(QString producerId, QString kind, int timeoutMs)
{
    LOGI("room_worker", "consumeAudio(" <<producerId.toStdString()<<", "<<kind.toStdString()<< ") called");
    try
    {
        auto consumer = core_->consume(producerId.toStdString(), kind.toStdString(), timeoutMs);
        if (consumer) {
            auto track = consumer->GetTrack();
            if (!track) {
                LOGE("room_worker", "Consumer has no track");
                QJsonObject err;
                err["from"] = QString::fromStdString("RoomWorker");
                err["func"] = QString::fromStdString("consumeAudio");
                err["what"] = QString::fromStdString("Consumer has no track");
                Q_EMIT errorCode(err);
                return;
            }
            Q_EMIT remoteAudioTrackReady(producerId, static_cast<void*>(track));
        } else {
            LOGE("room_worker", "Failed to create consumer");
            QJsonObject err;
            err["from"] = QString::fromStdString("RoomWorker");
            err["func"] = QString::fromStdString("consumeAudio");
            err["what"] = QString::fromStdString("Failed to create consumer");
            Q_EMIT errorCode(err);
        }
    }
    catch (const std::exception &e)
    {
        LOGE("room_worker", e.what());   
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("consumeAudio");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}
void RoomWorker::closeConsumer(QString consumerId)
{
    try
    {
        core_->closeConsumer(consumerId.toStdString());
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("closeConsumer");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::chatSend(QString msg, QString mode, QJsonArray sendTo, int timeoutMs)
{
    try
    {
        auto rs = core_->chatSend(
            msg.toStdString(), mode.toStdString(),
            RoomClient::json::parse(QJsonDocument(sendTo).toJson().constData()),
            timeoutMs);
        Q_EMIT chatSent(QJsonDocument::fromJson(QByteArray::fromStdString(rs.dump())).object());
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("chatSend");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::chatHistory(int startSeq, int endSeq, int timeoutMs)
{
    try
    {
        auto rs = core_->chatHistory(startSeq, endSeq, timeoutMs);
        Q_EMIT chatHist(QJsonDocument::fromJson(QByteArray::fromStdString(rs.dump())).array());
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("chatHistory");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::setGroup(int groupId, QString videoId, QString audioId, int timeoutMs)
{
    try
    {
        core_->setGroup(groupId, videoId.toStdString(), audioId.toStdString(), timeoutMs);
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("setGroup");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::delGroup(int groupId, int timeoutMs)
{
    try
    {
        core_->delGroup(groupId, timeoutMs);
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("delGroup");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::getGroups(int timeoutMs)
{
    try
    {
        std::vector<RoomClient::GroupUpdateData> groups = core_->getGroups(timeoutMs);
        QJsonArray groupsArray;
        for (const auto& group : groups) {
            QJsonObject groupObj;
            groupObj["groupId"] = group.groupId;
            groupObj["video_id"] = QString::fromStdString(group.video_id);
            groupObj["audio_id"] = QString::fromStdString(group.audio_id);
            groupObj["clientId"] = QString::fromStdString(group.clientId);
            groupsArray.append(groupObj);
        }
        LOGI("RoomWoker::getGroups emit groupsGot", groups.size());
        Q_EMIT groupsGot(groupsArray);
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("getGroups");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::refreshDevices()
{
    QVariantList videoDevices, audioDevices;
    auto video_list = local_->getVideoDevices();
    for(const auto& dev : video_list) {
        QVariantMap d;
        d["name"] = QString::fromStdString(dev.name);
        d["index"] = dev.index;
        d["isOpencv"] = dev.isOpencv;
        videoDevices.append(d);
    }

    auto audio_list = local_->getAudioDevices();
    for(const auto& dev : audio_list) {
        QVariantMap d;
        d["name"] = QString::fromStdString(dev.name);
        d["index"] = dev.index;
        d["isOpencv"] = false; // Not applicable
        audioDevices.append(d);
    }
    Q_EMIT devicesRefreshed(videoDevices, audioDevices);
}

void RoomWorker::startPublishing(int videoIndex, bool isOpencv, int audioIndex)
{
    try {
        // Stop previous publishing first
        stopPublishing();

        if (videoIndex >= 0) {
            auto type = isOpencv ? LocalTrackManager::TrackType::VideoOpenCV : LocalTrackManager::TrackType::Video;
            localVideoTrack_ = local_->GetTrack(type, videoIndex);
            if (localVideoTrack_) {
                videoProducerId_ = core_->startProducing(localVideoTrack_);
                LOGI("RoomWorker", "Video producer created: " << videoProducerId_);
                
                // Emit track pointer for local preview
                Q_EMIT localVideotrackReady(localVideoTrack_.get());

            } else {
                LOGE("RoomWorker", "Failed to create video track");
            }
        }

        if (audioIndex >= 0) {
            localAudioTrack_ = local_->GetTrack(LocalTrackManager::TrackType::Audio, audioIndex);
            if (localAudioTrack_) {
                audioProducerId_ = core_->startProducing(localAudioTrack_);
                LOGI("RoomWorker", "Audio producer created: " << audioProducerId_);
            } else {
                LOGE("RoomWorker", "Failed to create audio track");
            }
        }

        if (!videoProducerId_.empty() || !audioProducerId_.empty()) {
            std::string vpId = videoProducerId_.empty() ? "NULL" : videoProducerId_;
            std::string apId = audioProducerId_.empty() ? "NULL" : audioProducerId_;
            localGroupId_ = core_->setGroup(0, vpId, apId);
            LOGI("RoomWorker", "Set group for publishing, new groupId: " << localGroupId_);
            Q_EMIT publishingStarted();
        }
    } catch (const std::exception& e) {
        LOGE("RoomWorker", "Exception in startPublishing: " << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("startPublishing");
        err["what"] = QString::fromStdString(e.what());
        Q_EMIT errorCode(err);
        stopPublishing(); // Clean up on failure
    }
}

void RoomWorker::stopPublishing()
{
    try {
        Q_EMIT localVideotrackReady(nullptr); // Signal to clear local preview

        if (!videoProducerId_.empty()) {
            core_->stopProducing(videoProducerId_);
            LOGI("RoomWorker", "Stopped video producer: " << videoProducerId_);
            videoProducerId_.clear();
        }
        if (!audioProducerId_.empty()) {
            core_->stopProducing(audioProducerId_);
            LOGI("RoomWorker", "Stopped audio producer: " << audioProducerId_);
            audioProducerId_.clear();
        }
        if (localGroupId_ > 0) {
            core_->delGroup(localGroupId_);
            LOGI("RoomWorker", "Deleted group: " << localGroupId_);
            localGroupId_ = -1;
        }
        
        // Explicitly release track references to release camera/mic handles
        localVideoTrack_ = nullptr;
        localAudioTrack_ = nullptr;

        Q_EMIT publishingStopped();
    } catch (const std::exception& e) {
        LOGE("RoomWorker", "Exception in stopPublishing: " << e.what());
        Q_EMIT publishingStopped(); // Ensure state is updated even on error
    }
}

void RoomWorker::getOnlineUsers(int timeoutMs)
{
    try
    {
        auto rs = core_->getOnlineUsers(timeoutMs);
        Q_EMIT onlineUsersGot(QJsonDocument::fromJson(QByteArray::fromStdString(rs.dump())).array());
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("getOnlineUsers");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}
QString RoomWorker::lessonState(int timeoutMs)
{
    try
    {
        auto res = core_->lessonState(timeoutMs);
        return QString::fromStdString(res);
    }
    catch (const std::exception &e)
    {
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("lessonState");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
    return QStringLiteral("exception");
}

void RoomWorker::logComplete(int timeoutMs)
{
    try{
        auto log = idect_->end();
        core_->logComplete(log);
    }
    catch (const std::exception &e)
    {
        LOGE("roomworker", "logComplete" << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("lessonState");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}
void RoomWorker::attendanceOverride(const QString& studentId, const QString& status, const QString &reason, int timeoutMs)
{
    try{
        core_->attendanceOverride(studentId.toStdString(), status.toStdString(), reason.toStdString(), timeoutMs);
    }
    catch (const std::exception &e)
    {
        LOGE("roomworker", "logComplete" << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("attendanceOverride");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::attendanceOverride(const QString& studentId, const QString& status, int timeoutMs)
{
    try{
        core_->attendanceOverride(studentId.toStdString(), status.toStdString(), timeoutMs);
    }
    catch (const std::exception &e)
    {
        LOGE("roomworker", "logComplete" << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("attendanceOverride");
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}