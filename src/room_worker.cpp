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
        cbs.onClassEvent = [this](const RoomClient::UpdateEvent& evt) {
            QJsonObject obj;
            QJsonObject payload;
            if (!evt.data.is_null()) {
                QJsonDocument doc = QJsonDocument::fromJson(
                    QByteArray::fromStdString(evt.data.dump())
                );
                if (doc.isObject())
                    payload = doc.object();
            }
            LOGI("RoomWorker::onClassEvent", "id: " << evt.id << ", action: " << evt.action << ", data: " << evt.data.dump());
            Q_EMIT classEvent(QString::fromStdString(evt.id),
                            QString::fromStdString(evt.action),
                            payload);
        };

        cbs.onClassTimeEvent = [this](const RoomClient::UpdateEvent& evt) {
            QJsonObject obj;
            if (!evt.data.is_null()) {
                QJsonDocument doc = QJsonDocument::fromJson(
                    QByteArray::fromStdString(evt.data.dump())
                );
                if (doc.isObject())
                    obj = doc.object();
            }
            LOGI("RoomWorker::onClassTimeEvent", "id: " << evt.id << ", action: " << evt.action << ", data: " << evt.data.dump());
            Q_EMIT classTimeEvent(QString::fromStdString(evt.id),
                                QString::fromStdString(evt.action),
                                obj);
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
        local_ = &LocalTrackManager::Instance(idect_);
        return true;
    }
    catch (const std::exception &e)
    {
        core_.reset();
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
        // for (const auto& [groupId, info] : localGroups) {
        //     if(producerId == info.videoProducerId)
        //     {
        //         Q_EMIT remoteVideoTrackReady(producerId, static_cast<void*>(info.videoTrack.get()));
        //         return;
        //     }
        // }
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
        for (const auto& [groupId, info] : localGroups) {
            if(producerId == info.audioProducerId)
            {
                Q_EMIT remoteAudioTrackReady(producerId, static_cast<void*>(info.audioTrack.get()));
                return;
            }
        }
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
        LOGI("RoomWorker", "closeConsumer: " << consumerId.toStdString());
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
    QVariantList videoDevices;
    auto video_list = local_->ListOpenCvVideoDevices();
    for(const auto& dev : video_list) {
        QVariantMap d;
        d["name"] = QString::fromStdString(dev.name);
        d["index"] = dev.index;
        d["isOpencv"] = true;
        videoDevices.append(d);
        Q_EMIT devicesRefreshed(videoDevices, 1);
    }

    QVariantList audioDevices;
    auto audio_list = local_->getAudioDevices();
    for(size_t i = 0; i < audio_list.size(); ++i) {
        const auto& dev = audio_list[i];
        QVariantMap d;
        d["name"] = QString::fromStdString(dev.name);
        d["index"] = static_cast<int>(i);
        d["isOpencv"] = false; // Not applicable
        audioDevices.append(d);
        Q_EMIT devicesRefreshed(audioDevices, 4);
    }

    QVariantList monitors;
    auto monitor_list = local_->getMonitors();
    for(const auto& dev : monitor_list) {
        QVariantMap d;
        d["name"] = QString::fromStdString(dev.name);
        d["index"] = dev.index;
        d["isOpencv"] = false; // Not applicable
        monitors.append(d);
        Q_EMIT devicesRefreshed(monitors, 3);
    }

    QVariantList windows;
    auto window_list = local_->getWindows();
    for(const auto& dev : window_list) {
        QVariantMap d;
        d["name"] = QString::fromStdString(dev.name);
        d["index"] = dev.index;
        d["isOpencv"] = false; // Not applicable
        windows.append(d);
        Q_EMIT devicesRefreshed(windows, 2);
    }

    QVariantList webrtcs;
    auto webrtc_list = local_->ListWebRtcVideoDevices();
    for(const auto& dev : webrtc_list) {
        QVariantMap d;
        d["name"] = QString::fromStdString(dev.name);
        d["index"] = dev.index;
        d["isOpencv"] = false; // Not applicable
        webrtcs.append(d);
        Q_EMIT devicesRefreshed(webrtcs, 0);
    }
}

void RoomWorker::startPublishing(int videoIndex, bool isOpencv, int audioIndex)
{
    try {
        // Stop previous publishing first
        stopPublishing();

        if (videoIndex >= 0) {
            auto type = isOpencv ? LocalTrackManager::VideoTrackType::kOpenCV : LocalTrackManager::VideoTrackType::kWebRTC;
            localVideoTrack_ = local_->GetVideoTrack(type, videoIndex);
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
            auto audio_devices = local_->getAudioDevices();
            if (audioIndex < audio_devices.size()) {
                localAudioTrack_ = local_->GetAudioTrack(&audio_devices[audioIndex].id);
                if (localAudioTrack_) {
                    audioProducerId_ = core_->startProducing(localAudioTrack_);
                    LOGI("RoomWorker", "Audio producer created: " << audioProducerId_);
                } else {
                    LOGE("RoomWorker", "Failed to create audio track");
                }
            } else {
                LOGE("RoomWorker", "Audio device index out of bounds");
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

void RoomWorker::startPublishing(int videoIndex, int type_, int audioIndex)
{
    int newGroupId = -1;
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> vtrack = nullptr;
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> atrack = nullptr;
    std::string vpId;
    std::string apId;
    LocalTrackManager::VideoTrackType type;
    
    if(type_ == 0) {
        type = LocalTrackManager::VideoTrackType::kWebRTC;
    } else if(type_ == 1) {
        type = LocalTrackManager::VideoTrackType::kWindow;
    } else if(type_ == 2) {
        type = LocalTrackManager::VideoTrackType::kMonitor;
    }
    try {
        if (videoIndex >= 0) {
            vtrack = local_->GetVideoTrack(type, videoIndex);
            if (vtrack) {
                vpId = core_->startProducing(vtrack);
                LOGI("RoomWorker", "Video producer created: " << vpId);

            } else {
                LOGE("RoomWorker", "Failed to create video track");
            }
        }

        if (audioIndex >= 0) {
            auto audio_devices = local_->getAudioDevices();
            if (audioIndex < audio_devices.size()) {
                atrack = local_->GetAudioTrack(&audio_devices[audioIndex].id);
                if (atrack) {
                    apId = core_->startProducing(atrack);
                    LOGI("RoomWorker", "Audio producer created: " << apId);
                } else {
                    LOGE("RoomWorker", "Failed to create audio track");
                }
            } else {
                LOGE("RoomWorker", "Audio device index out of bounds");
            }
        }

        if (!vpId.empty() || !apId.empty()) {
            vpId = vpId.empty() ? "NULL" : vpId;
            apId = apId.empty() ? "NULL" : apId;
            newGroupId = core_->setGroup(0, vpId, apId);
            LOGI("RoomWorker", "Set group for publishing, new groupId: " << newGroupId);

            GroupMediaInfo info;
            info.videoTrack = vtrack;
            info.audioTrack = atrack;
            info.videoProducerId = vpId;
            info.audioProducerId = apId;

            localGroups[newGroupId] = info;

            Q_EMIT groupPublished(
                newGroupId,
                QString::fromStdString(vpId),
                vtrack.get(),
                QString::fromStdString(apId),
                atrack.get()
            );
        }
    } catch (const std::exception& e) {
        LOGE("RoomWorker", "Exception in startPublishing: " << e.what());
        QJsonObject err;
        err["from"] = QString::fromStdString("RoomWorker");
        err["func"] = QString::fromStdString("startPublishing");
        err["what"] = QString::fromStdString(e.what());
        Q_EMIT errorCode(err);
        try{
            if(!vpId.empty()){
                core_->stopProducing(vpId);
            }
            if(!apId.empty()){
                core_->stopProducing(apId);
            }
            if (newGroupId > 0) {
                core_->delGroup(newGroupId);
                LOGI("RoomWorker", "Deleted (cleanup) group: " << newGroupId);
                localGroups.erase(newGroupId);
            }
        } catch(const std::exception& cleanupErr)
        {
            LOGE("RoomWorker", "Exception during cleanup: " << cleanupErr.what());
        }
    }
}

void RoomWorker::stopPublishing(int groupId)
{
    try {
        auto it = localGroups.find(groupId);
        if (it == localGroups.end()) {
            LOGI("RoomWorker", "stopPublishing: groupId not found -> " << groupId);
            return;
        }

        GroupMediaInfo& info = it->second;

        if (!info.videoProducerId.empty()) {
            core_->stopProducing(info.videoProducerId);
            LOGI("RoomWorker", "Stopped video producer: " << info.videoProducerId);
            info.videoProducerId.clear();
        }

        if (!info.audioProducerId.empty()) {
            core_->stopProducing(info.audioProducerId);
            LOGI("RoomWorker", "Stopped audio producer: " << info.audioProducerId);
            info.audioProducerId.clear();
        }

        // 그룹 삭제 요청
        if (groupId > 0) {
            core_->delGroup(groupId);
            LOGI("RoomWorker", "Deleted group: " << groupId);
        }

        // 트랙 리소스 해제
        info.videoTrack = nullptr;
        info.audioTrack = nullptr;

        // 맵에서 제거
        localGroups.erase(it);

        Q_EMIT groupStoped(groupId);

    } catch (const std::exception& e) {
        LOGE("RoomWorker", "Exception in stopPublishing: " << e.what());
        Q_EMIT groupStoped(groupId);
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

// ----- class management -----
void RoomWorker::createClass(const QString& classId, int timeoutMs) {
    try {
        core_->createClass(classId.toStdString(), timeoutMs);
    } catch (const std::exception& e) {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "createClass";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::editClass(const QString& classId, const RoomClient::ClassUpdate& updates, int timeoutMs) {
    try {
        core_->editClass(classId.toStdString(), updates, timeoutMs);
    } catch (const std::exception& e) {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "editClass";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::deleteClass(const QString& classId, bool hard, int timeoutMs) {
    try {
        LOGI("RoomWorker", "deleteClass: " << classId.toStdString() << ", hard=" << hard);
        core_->deleteClass(classId.toStdString(), hard, timeoutMs);
    } catch (const std::exception& e) {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "deleteClass";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

RoomClient::ClassInfoData RoomWorker::classInfo(const QString& roomName, int timeoutMs) {
    try {
        return core_->classInfo(roomName.toStdString(), timeoutMs);
    } catch (const std::exception& e) {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "classInfo";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
        return {};
    }
}
void RoomWorker::listClasses(bool includeDead, int timeoutMs)
{
    try
    {
        auto rs = core_->listClasses(includeDead, timeoutMs);

        // rs 는 std::vector<ClassData>
        QJsonArray arr;
        for (const auto& c : rs) {
            // nlohmann::json 변환 후 → QJsonObject
            nlohmann::json j = c;
            QJsonObject obj = QJsonDocument::fromJson(
                QByteArray::fromStdString(j.dump())
            ).object();
            arr.append(obj);
        }

        Q_EMIT classesGot(arr);
    }
    catch (const std::exception& e)
    {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "listClasses";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}


// --- LessonTime 관련 ---
void RoomWorker::addClassTime(const QString& classId,
                            const QString& startWeekday,
                            const QString& startTime,
                            const QString& endWeekday,
                            const QString& endTime,
                            const QString& timezone,
                            int early_open_window,
                            int timeoutMs) {
    try {
        core_->addClassTime(classId.toStdString(),
                            startWeekday.toStdString(),
                            startTime.toStdString(),
                            endWeekday.toStdString(),
                            endTime.toStdString(),
                            timezone.toStdString(),
                            early_open_window,
                            timeoutMs);
    } catch (const std::exception& e) {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "addClassTime";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::editClassTime(QString lessonTimeId,
                                const RoomClient::LessonTimeUpdate& updates,
                                int timeoutMs) {
    try {
        core_->editClassTime(lessonTimeId.toStdString(), updates, timeoutMs);
    } catch (const std::exception& e) {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "editClassTime";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::deleteClassTime(QString lessonTimeId, int timeoutMs) {
    try {
        core_->deleteClassTime(lessonTimeId.toStdString(), timeoutMs);
    } catch (const std::exception& e) {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "deleteClassTime";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::listClassTime(const QString& classId, int timeoutMs)
{
    try
    {
        auto rs = core_->listClassTime(classId.toStdString(), timeoutMs);

        QJsonArray arr;
        for (const auto& t : rs) {
            nlohmann::json j = t;
            QJsonObject obj = QJsonDocument::fromJson(
                QByteArray::fromStdString(j.dump())
            ).object();
            arr.append(obj);
        }

        Q_EMIT classTimesGot(arr);
    }
    catch (const std::exception& e)
    {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "listClassTime";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::listRoomsByClass(const QString& classId,
                             int limit,
                             int offset,
                             int timeoutMs)
{
    try
    {
        LOGI("listRoomsByClass",
             "classId=" << classId.toStdString()
             << ", limit=" << limit
             << ", offset=" << offset
             << ", timeoutMs=" << timeoutMs);
        auto rs = core_->listRoomsByClass(classId.toStdString(), limit, offset, timeoutMs);
        json j = rs;
        LOGI("listRoomsByClass", "Result JSON:\n" << j.dump(2));
        QJsonDocument doc = QJsonDocument::fromJson(
            QByteArray::fromStdString(j.dump())
        );
        Q_EMIT listRoomsGot(doc.object());
    }
    catch (const std::exception& e)
    {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "getAttendanceResults";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}
void RoomWorker::getAttendanceResults(const QString& roomUUID, int timeoutMs)
{
    try
    {
        auto rs = core_->getAttendanceResults(roomUUID.toStdString(), timeoutMs);
        json j = rs;
        QJsonDocument doc = QJsonDocument::fromJson(
            QByteArray::fromStdString(j.dump())
        );
        Q_EMIT attendanceResultsGot(doc.object());
    }
    catch (const std::exception& e)
    {
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "getAttendanceResults";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::getMyAttendance(int limit, qint64 start, qint64 end, int timeoutMs) {
    try {
        LOGI("getMyAttendance",
             "limit=" << limit
             << ", start=" << start
             << ", end=" << end
             << ", timeoutMs=" << timeoutMs);

        // 🔹 core_는 RoomClient 인스턴스로 가정
        auto rs = core_->getMyAttendance(limit,
                                         (start > 0 ? std::optional<uint64_t>(start) : std::nullopt),
                                         (end > 0 ? std::optional<uint64_t>(end) : std::nullopt),
                                         timeoutMs);

        // 🔹 JSON 변환
        nlohmann::json j = rs;
        QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(j.dump()));

        LOGI("getMyAttendance", "Emitting signal with " << rs.records.size() << " records");

        // 🔹 결과 전송 (QML에서 Connections.onMyAttendanceGot 로 수신)
        Q_EMIT myAttendanceGot(doc.object());
    }
    catch (const std::exception& e) {
        LOGE("RoomWorker::getMyAttendance", e.what());
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "getMyAttendance";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}

void RoomWorker::updateAttendanceResult(const QString& roomId,
                                        const QString& attendeeId,
                                        const QString& status,
                                        const QString& reason,
                                        bool guest,
                                        int timeoutMs)
{
    try {
        LOGI("updateAttendanceResult",
             "room=" << roomId.toStdString()
             << ", attendee=" << attendeeId.toStdString()
             << ", status=" << status.toStdString()
             << ", reason=" << reason.toStdString()
             << ", guest=" << guest);

        auto rs = core_->updateAttendanceResult(roomId.toStdString(),
                                                attendeeId.toStdString(),
                                                status.toStdString(),
                                                reason.toStdString(),
                                                guest,
                                                timeoutMs);

        nlohmann::json j = rs;
        QJsonDocument doc = QJsonDocument::fromJson(
            QByteArray::fromStdString(j.dump()));
        Q_EMIT attendanceUpdated(doc.object());
    }
    catch (const std::exception& e) {
        LOGE("RoomWorker::updateAttendanceResult", e.what());
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "updateAttendanceResult";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}
void RoomWorker::create_account(const QString& id, const QString& name, const QString& pwd, int timeoutMs){
    try {

        auto rs = core_->creatAccount(id.toStdString(), name.toStdString(), pwd.toStdString(), timeoutMs);

        nlohmann::json j = rs;
        auto account_id = j.at("account_id").get<std::string>();
        auto account_uuid = j.at("account_uuid").get<std::string>();
        auto name = j.at("name").get<std::string>();
        Q_EMIT accountCreated(QString::fromStdString(account_id), QString::fromStdString(account_uuid), QString::fromStdString(name));
    }
    catch (const std::exception& e) {
        LOGE("RoomWorker:create_account", e.what());
        QJsonObject err;
        err["from"] = "RoomWorker";
        err["func"] = "create_account";
        err["what"] = QString::fromUtf8(e.what());
        Q_EMIT errorCode(err);
    }
}