#pragma once
#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <memory>
#include "room_client.hpp"        // 기존 RoomClient
#include "LocalTrackManager.hpp"  // 로컬 트랙(선택)
#include "video_track_renderer.hpp"
#include <detect_eyes.hpp>

namespace webrtc {
    class MediaStreamTrackInterface;
}

class RoomWorker : public QObject {
    Q_OBJECT
public:
    struct GroupMediaInfo {
        rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> videoTrack;
        rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> audioTrack;
        std::string videoProducerId;
        std::string audioProducerId;
    };
    explicit RoomWorker(const QString& baseUrl, QObject* parent=nullptr);
public Q_SLOTS:
    bool initialize();
    void dystroy();

    void login(const QString& id, const QString& pwd, int timeoutMs = 8000);
    void createRoom(const QString& roomId, int timeoutMs = 8000);
    void join(QString roomId, QString userId, int timeoutMs = 8000);
    void leave(int timeoutMs = 8000);

    void lessonStart(int timeoutMs = 8000);
    QString lessonState(int timeoutMs = 8000);
    void lessonEnd(int timeoutMs = 8000);
    void logBackup(int timeoutMs = 8000);
    void logComplete(int timeoutMs = 8000);
    void attendanceOverride(const QString& studentId, const QString& status, const QString &reason, int timeoutMs = 8000);
    void attendanceOverride(const QString& studentId, const QString& status, int timeoutMs = 8000);

    // 미디어 장치 및 발행
    void refreshDevices();
    void startPublishing(int videoIndex, bool isOpencv, int audioIndex);
    void stopPublishing();

    //type: 0: cam(webrtc), 1: (window), 2: (monitor)
    void startPublishing(int videoIndex, int type_, int audioIndex);
    void stopPublishing(int groupId);

    // 원격 consume
    void consumeVideo(QString producerId, QString kind = "video", int timeoutMs = 8000);
    void consumeAudio(QString producerId, QString kind = "audio", int timeoutMs = 8000);
    void closeConsumer(QString consumerId);

    // 채팅/그룹
    void chatSend(QString msg, QString mode, QJsonArray sendTo, int timeoutMs=8000);
    void chatHistory(int startSeq, int endSeq, int timeoutMs=8000);
    void setGroup(int groupId, QString videoId, QString audioId, int timeoutMs=8000);
    void delGroup(int groupId, int timeoutMs=8000);
    void getGroups(int timeoutMs=8000);
    void getOnlineUsers(int timeoutMs=8000);

    // --- Class 관련 ---
    void createClass(const QString& class_name, int timeoutMs = 8000);
    void editClass(const QString& classId, const RoomClient::ClassUpdate& updates, int timeoutMs = 8000);
    void deleteClass(const QString& classId, bool hard = false, int timeoutMs = 8000);
    RoomClient::ClassInfoData classInfo(const QString& roomName, int timeoutMs = 8000);
    void listClasses(bool includeDead = false, int timeoutMs = 8000);
    // --- LessonTime 관련 ---
    void addClassTime(const QString& classId,
                                                    const QString& startWeekday,
                                                    const QString& startTime,
                                                    const QString& endWeekday,
                                                    const QString& endTime,
                                                    const QString& timezone,
                                                    int early_open_window,
                                                    int timeoutMs = 8000);
    void editClassTime(QString lessonTimeId,
                                                    const RoomClient::LessonTimeUpdate& updates,
                                                    int timeoutMs = 8000);
    void deleteClassTime(QString lessonTimeId, int timeoutMs = 8000);
    void listClassTime(const QString& classId, int timeoutMs = 8000);

    void listRoomsByClass(const QString& classId,
                             int limit,
                             int offset,
                             int timeoutMs = 8000);
    void getAttendanceResults(const QString& roomUUID, int timeoutMs = 8000);
    void getMyAttendance(int limit, qint64 start = 0, qint64 end = 0, int timeoutMs = 8000);
    void updateAttendanceResult(const QString& roomId,
                                const QString& attendeeId,
                                const QString& status,
                                const QString& reason,
                                bool guest,
                                int timeoutMs);
Q_SIGNALS:
    void loggedIn(QString id);
    void joined(QString roomId, QString userId, bool isCreator);
    void left();

    void transportStateChanged(QString kind, QString state);
    void chatReceived(QJsonObject message);
    void groupCreated(QJsonObject groupData);
    void groupEdited(QJsonObject groupData);
    void groupDeleted(int groupId);

    void produced(QString producerId);
    // Note: This signal is being replaced by videoTrackReady for clarity
    // void consumed(QString consumerId, QObject* renderer); 

    // A raw track pointer is sent from worker thread to main thread.
    void remoteVideoTrackReady(QString producerId, void* track);
    void remoteAudioTrackReady(QString producerId, void* track);

    void chatSent(QJsonObject result);
    void chatHist(QJsonArray result);
    void groupsGot(QJsonArray groups);
    void onlineUsersGot(QJsonArray users);
    //type  0: webrtc, 1: opencvcam, 2: window, 3: monitor, 4: audio
    void devicesRefreshed(QVariantList Devices, int type);
    void publishingStarted();
    void publishingStopped();
    void localVideotrackReady(void* track);
    void logCompl(QJsonObject log);
    void lessonStarted(const uint64_t);
    void lessonEnded(const uint64_t, const uint64_t);
    void attendanceChecked(QJsonObject result);
    void errorCode(QJsonObject message);

    void groupPublished(int groupId, QString vpid, void* vtrack, QString aid, void* atrack);
    void groupStoped(int groupId);

    void classEvent(QString id, QString action, QJsonObject data);
    void classTimeEvent(QString id, QString action, QJsonObject data);
    void classesGot(QJsonArray classes);
    void classTimesGot(QJsonArray times);

    void listRoomsGot(QJsonObject result);
    void attendanceResultsGot(QJsonObject result);
    void myAttendanceGot(QJsonObject result);
    void attendanceUpdated(QJsonObject result);
private:
    std::unique_ptr<RoomClient> core_{nullptr};
    std::unique_ptr<LocalTrackManager> local_{nullptr}; // 선택
    std::shared_ptr<EyesDetector> idect_{nullptr};
    QString roomId_, userId_, baseUrl_;

    // For publishing
    std::string videoProducerId_, audioProducerId_;
    int localGroupId_ = -1;
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> localVideoTrack_;
    rtc::scoped_refptr<webrtc::MediaStreamTrackInterface> localAudioTrack_;
    std::map<int, GroupMediaInfo> localGroups;

    uint64_t lesson_start_server_ts = 0;
    bool isCreator = false;
};
