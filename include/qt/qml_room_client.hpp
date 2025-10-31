#pragma once
#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QThread>
#include <objbase.h>
#include <QTimer>
#include <qt/qml_group.hpp>
#include <log.hpp>
#include <qt/qml_class.hpp>
#include <qt/qml_class_time.hpp>

class RoomWorker;
namespace webrtc { class MediaStreamTrackInterface; }

class MtaThread : public QThread {
  Q_OBJECT
protected:
  void run() override {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
      // TODO: log
    }
    // (optional) MFStartup(MF_VERSION);
    QThread::run();
    // (optional) MFShutdown();
    CoUninitialize();
  }
};

class QmlRoomClient : public QObject {
    Q_OBJECT
    // --- UI 바인딩용 상태/오류/인증 ---
    Q_PROPERTY(bool joining     READ joining     NOTIFY joiningChanged)
    Q_PROPERTY(bool loggingIn   READ loggingIn   NOTIFY loggingInChanged)
    Q_PROPERTY(bool loggedIn    READ loggedIn    NOTIFY loggedInChanged)
    Q_PROPERTY(QString loggedInID READ loggedInID NOTIFY loggedInIDChanged)
    Q_PROPERTY(QString lastError READ lastError  NOTIFY lastErrorChanged)

    // --- 룸 상태/디바이스 ---
    Q_PROPERTY(bool joined      READ joined      NOTIFY joinedChanged)
    Q_PROPERTY(QString roomId   READ roomId      NOTIFY roomIdChanged)
    Q_PROPERTY(QString userId   READ userId      NOTIFY userIdChanged)
    Q_PROPERTY(bool isCreator   READ isCreator   NOTIFY isCreatorChanged)
    Q_PROPERTY(QVariantList openCvCamlist READ openCvCamlist NOTIFY openCvCamlistChanged)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioDevicesChanged)
    Q_PROPERTY(QVariantList webCamlist READ webCamlist NOTIFY webCamlistChanged)
    Q_PROPERTY(QVariantList monitorlist READ monitorlist NOTIFY monitorlistChanged)
    Q_PROPERTY(QVariantList windowlist READ windowlist NOTIFY windowlistChanged)
    Q_PROPERTY(bool publishing  READ publishing  NOTIFY publishingChanged)

    Q_PROPERTY(QJsonObject attendanceResult READ attendanceResult NOTIFY attendanceResultChanged)

    Q_PROPERTY(ClassListModel* classModel READ classModel CONSTANT)
    Q_PROPERTY(ClassTimeListModel* classTimeModel READ classTimeModel CONSTANT)

public:
    explicit QmlRoomClient(QObject* parent=nullptr);
    ~QmlRoomClient();

    // Actions
    Q_INVOKABLE void login(const QString& id, const QString& pwd);
    Q_INVOKABLE void join(const QString& roomId, const QString& userId);
    Q_INVOKABLE void leave();
    Q_INVOKABLE QJsonObject creatAccount(const QString& id, const QString& name, const QString& pwd, int timeoutMs = 8000);
    
    //lesson
    Q_INVOKABLE void lessonStart();
    Q_INVOKABLE void lessonEnd();
    Q_INVOKABLE QString lessonState();

    // Publishing
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void startPublishing(const QVariantMap& videoDevice, const QVariantMap& audioDevice);
    Q_INVOKABLE void stopPublishing();

    //type: 0: cam(webrtc), 1: (window), 2: (monitor)
    Q_INVOKABLE void startGroupPublishing(const int videoIndex, const int type, int audioIndex);
    Q_INVOKABLE void stopGroupPublishing(const int groupId);
    // Consuming
    Q_INVOKABLE void consumeVideo(const QString& producerId, const QString& kind="video");
    Q_INVOKABLE void consumeAudio(const QString& audioId, const QString& kind="audio");
    Q_INVOKABLE void closeConsumer(const QString& consumerId);

    // Misc
    Q_INVOKABLE void chatSend(const QString& msg, const QString& mode="ALL",
                              const QJsonArray& sendTo = {}, int timeoutMs=8000);
    Q_INVOKABLE void refreshGroups();
    Q_INVOKABLE void refreshOnline();
    Q_INVOKABLE void clearError() { setLastError(QString()); }

    // class 관리
    Q_INVOKABLE void createClass(const QString& classId, int timeoutMs = 8000);
    Q_INVOKABLE void deleteClass(const QString& classId, bool hard = false, int timeoutMs = 8000);
    Q_INVOKABLE void editClass(const QString& classId, const QJsonObject& updates, int timeoutMs = 8000);
    Q_INVOKABLE void listClasses(int timeoutMs = 8000);
    
    // --- ClassTime ---
    Q_INVOKABLE void addClassTime(const QString& classId,
                      const QString& startWeekday,
                      const QString& startTime,
                      const QString& endWeekday,
                      const QString& endTime,
                      const QString& timezone,
                      int earlyOpenWindow,
                      int timeoutMs = 8000);
    Q_INVOKABLE void editClassTime(QString lessonTimeId, const QJsonObject& updates, int timeoutMs = 8000);
    Q_INVOKABLE void deleteClassTime(QString lessonTimeId, int timeoutMs = 8000);
    Q_INVOKABLE void listClassTime(const QString& classId, int timeoutMs = 8000);

    Q_INVOKABLE void listRoomsByClass(const QString& classId,
                             int limit,
                             int offset,
                             int timeoutMs = 8000);
    Q_INVOKABLE void getAttendanceResults(const QString& roomUUID, int timeoutMs = 8000);
    Q_INVOKABLE void getMyAttendance(int limit, qint64 start = 0, qint64 end = 0, int timeoutMs = 8000);
    Q_INVOKABLE void updateAttendanceResult(const QString& roomId,
                                            const QString& attendeeId,
                                            const QString& status,
                                            const QString& reason,
                                            bool guest,
                                            int timeoutMs = 8000);
    // Getters
    bool joined() const { return joined_; }
    bool isCreator() const { return isCreator_; }
    QString roomId() const { return roomId_; }
    QString userId() const { return userId_; }
    QVariantList openCvCamlist() const { return openCvCamlist_; }
    QVariantList audioDevices() const { return audioDevices_; }
    QVariantList webCamlist() const { return webCamlist_; }
    QVariantList monitorlist() const { return monitorlist_; }
    QVariantList windowlist() const { return windowlist_; }

    bool publishing() const { return publishing_; }
    bool joining() const { return joining_; }
    QString lastError() const { return lastError_; }
    bool loggingIn() const { return loggingIn_; }
    bool loggedIn() const { return loggedIn_; }
    QString loggedInID() const { return loggedInID_; }
    QJsonObject attendanceResult() const { return attendanceResult_; }

    ClassListModel* classModel() const { return classModel_; }
    ClassTimeListModel* classTimeModel() const { return classTimeModel_; }

Q_SIGNALS:
    // 상태/오류/인증
    void joiningChanged();
    void loggingInChanged();
    void loggedInChanged();
    void loggedInIDChanged();
    void lastErrorChanged();

    // 룸/디바이스/기타
    void chatHistory(int startSeq, int endSeq);
    void joinedChanged();
    void isCreatorChanged();
    void roomIdChanged();
    void userIdChanged();

    void attendanceResultChanged();
    void groupsReset(QJsonArray groups);
    void groupCreated(const QVariantMap &groupData);
    void groupEdited(const QVariantMap &groupData);
    void groupDeleted(int groupId);

    void openCvCamlistChanged();
    void audioDevicesChanged();
    void webCamlistChanged();
    void monitorlistChanged();
    void windowlistChanged();

    void publishingChanged();

    void transportStateChanged(QString kind, QString state);
    void chatReceived(QJsonObject message);

    void produced(QString producerId);
    void consumed(QString producerId, qint64 trackPtr);
    void localVideotrackReady(qint64 trackPtr);
    void chatSent(QJsonObject result);
    void chatHist(QJsonArray result);
    void groupsGot(QJsonArray groups);
    void onlineUsersGot(QJsonArray users);

    void errorCode(QJsonObject message);

    void listRoomsGot(QJsonObject result);
    void attendanceResultsGot(QJsonObject result);
    void myAttendanceGot(QJsonObject result);
    void attendanceUpdated(QJsonObject result);
private:
    // Setters (NOTIFY emit 포함)
    void setJoining(bool v) {
      if (joining_ == v) return;
      joining_ = v;
      Q_EMIT joiningChanged();
    }
    void setLastError(const QString& e) {
      if (lastError_ == e) return;
      lastError_ = e;
      Q_EMIT lastErrorChanged();
    }
    void setJoined(bool v) {
      if (joined_ == v) return;
      joined_ = v;
      Q_EMIT joinedChanged();
    }
    void setCreator(bool t) {
      LOGI("isCreator", "bool: " << t);
      if (isCreator_ == t) return;
      isCreator_ = t;
      Q_EMIT isCreatorChanged();
    }
    void setPublishing(bool v) {
      if (publishing_ == v) return;
      publishing_ = v;
      Q_EMIT publishingChanged();
    }
    void setLoggingIn(bool v) {
      if (loggingIn_ == v) return;
      loggingIn_ = v;
      Q_EMIT loggingInChanged();
    }
    void setLoggedIn(bool v) {
      if (loggedIn_ == v) return;
      loggedIn_ = v;
      Q_EMIT loggedInChanged();
    }
    void setLoggedInID(const QString& id) {
      if (loggedInID_ == id) return;
      loggedInID_ = id;
      Q_EMIT loggedInIDChanged();
    }
    void setAttendanceResult(const QJsonObject& res)
    {
      if(attendanceResult_ == res) return;
      attendanceResult_ = res;
      Q_EMIT attendanceResultChanged();
    }
private:
    RoomWorker* worker_{nullptr};
    QThread*    thread_{nullptr};

    bool joined_{false};
    bool joining_{false};
    QString roomId_, userId_;
    QVariantList openCvCamlist_{}, audioDevices_{}, webCamlist_{}, monitorlist_{}, windowlist_{};
    bool publishing_{false};
    bool isCreator_{false};
    QString lastError_{};

    bool loggingIn_{false};
    bool loggedIn_{false};
    QJsonObject attendanceResult_{};
    QString loggedInID_{};
    QTimer backupTimer;

    ClassListModel* classModel_{ new ClassListModel(this) };
    ClassTimeListModel* classTimeModel_{ new ClassTimeListModel(this) };
};
