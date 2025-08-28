#include "room_worker.hpp"
#include <QJsonDocument>
#include <QThread>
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
        core_ = std::make_unique<RoomClient>(
            baseUrl_.toStdString(),
            /*timeout*/ 5000,
            /*close_cb*/ nullptr,
            /*groups_cb*/ [this](const RoomClient::json &j)
            {
            auto obj = QJsonDocument::fromJson(QByteArray::fromStdString(j.dump())).array();
            Q_EMIT groupsUpdated(obj); },
            /*chat_recv*/ [this](const RoomClient::json &j)
            {
            auto obj = QJsonDocument::fromJson(QByteArray::fromStdString(j.dump())).object();
            Q_EMIT chatReceived(obj); },
            /*transport_cb*/ [this](const RoomClient::TransportKind &k, const std::string &s)
            { Q_EMIT transportStateChanged(QString::fromStdString(k), QString::fromStdString(s)); });
        local_ = std::make_unique<LocalTrackManager>();
        return true;
    }
    catch (const std::exception &e)
    {
        core_.reset();
        local_.reset();
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
        return false;
    }
}

void RoomWorker::dystroy()
{
    Q_ASSERT(QThread::currentThread() == thread());  
    core_.reset();
    local_.reset();
}

void RoomWorker::join(QString roomId, QString userId, int timeoutMs)
{
    try
    {
        core_->join(roomId.toStdString(), userId.toStdString(), timeoutMs);
        roomId_ = roomId;
        userId_ = userId;
        Q_EMIT joined(roomId_, userId_);
    }
    catch (const std::exception &e)
    {
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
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
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
    }
    Q_EMIT left();
}

void RoomWorker::startLocalVideo(int deviceIndex, int timeoutMs)
{
    try
    {
        auto track = local_->GetTrack(LocalTrackManager::TrackType::Video, deviceIndex);
        if (!track)
        {
            Q_EMIT errorOccurred("Failed to create local video track");
            return;
        }
        auto id = core_->startProducing(track, timeoutMs);
        if (id.empty())
        {
            Q_EMIT errorOccurred("startProducing returned empty id");
            return;
        }
        Q_EMIT produced(QString::fromStdString(id));
    }
    catch (const std::exception &e)
    {
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
    }
}

void RoomWorker::stopProducing(QString producerId)
{
    try
    {
        core_->stopProducing(producerId.toStdString());
    }
    catch (const std::exception &e)
    {
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
    }
}

void RoomWorker::consumeVideo(QString producerId, QString kind, int timeoutMs)
{
    try
    {
        auto r = core_->consume(producerId.toStdString(), kind.toStdString(), timeoutMs);
        // TODO: thread worker 문제
    }
    catch (const std::exception &e)
    {
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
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
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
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
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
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
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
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
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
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
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
    }
}

void RoomWorker::getGroups(int timeoutMs)
{
    try
    {
        auto rs = core_->getGroups(timeoutMs);
        Q_EMIT groupsUpdated(QJsonDocument::fromJson(QByteArray::fromStdString(rs.dump())).array());
    }
    catch (const std::exception &e)
    {
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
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
        Q_EMIT errorOccurred(QString::fromUtf8(e.what()));
    }
}
