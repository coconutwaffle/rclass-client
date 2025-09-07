#pragma once
#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QThread>
#include <objbase.h>
#include <qml_group.hpp>

class RoomWorker;
namespace webrtc {
    class MediaStreamTrackInterface;
}

class MtaThread : public QThread {
  Q_OBJECT
protected:
  void run() override {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
      // 여긴 디버그 로그 정도만. 실패 시에도 WebRTC가 내부에서 초기화할 수 있으나
      // 일관성을 위해 성공을 기대하는 구조가 좋음.
    }

    // (선택) Media Foundation 경로를 쓴다면:
    // MFStartup(MF_VERSION);

    QThread::run();

    // (선택) MFShutdown();
    CoUninitialize();
  }
};

class QmlRoomClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool joined READ joined NOTIFY joinedChanged)
    Q_PROPERTY(QString roomId READ roomId NOTIFY roomIdChanged)
    Q_PROPERTY(QString userId READ userId NOTIFY userIdChanged)
    Q_PROPERTY(bool isCreator READ isCreator NOTIFY userIdChanged)
    Q_PROPERTY(QVariantList videoDevices READ videoDevices NOTIFY videoDevicesChanged)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioDevicesChanged)
    Q_PROPERTY(bool publishing READ publishing NOTIFY publishingChanged)
public:
    explicit QmlRoomClient(QObject* parent=nullptr);
    ~QmlRoomClient();

    Q_INVOKABLE void join(const QString& roomId, const QString& userId);
    Q_INVOKABLE void leave();

    // Publishing
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void startPublishing(const QVariantMap& videoDevice, const QVariantMap& audioDevice);
    Q_INVOKABLE void stopPublishing();

    // Consuming
    Q_INVOKABLE void consumeVideo(const QString& producerId, const QString& kind="video");
    Q_INVOKABLE void consumeAudio(const QString& audioId, const QString& kind="auidio");
    Q_INVOKABLE void closeConsumer(const QString& consumerId);

    Q_INVOKABLE void chatSend(const QString& msg, const QString& mode="ALL", const QJsonArray& sendTo = {}, int timeoutMs=8000);
    Q_INVOKABLE void refreshGroups();
    Q_INVOKABLE void refreshOnline();

    bool joined() const { return joined_; }
    bool isCreator() const { return isCreator_; }
    QString roomId() const { return roomId_; }
    QString userId() const { return userId_; }
    QVariantList videoDevices() const { return videoDevices_; }
    QVariantList audioDevices() const { return audioDevices_; }
    bool publishing() const { return publishing_; }

Q_SIGNALS:
    void chatHistory(int startSeq, int endSeq);
    void joinedChanged();
    void isCreatorChanged();
    void roomIdChanged();
    void userIdChanged();
    void groupsReset(QJsonArray groups);
    void groupCreated(const QVariantMap &groupData);
    void groupEdited(const QVariantMap &groupData);
    void groupDeleted(int groupId);
    void videoDevicesChanged();
    void audioDevicesChanged();
    void publishingChanged();

    void transportStateChanged(QString kind, QString state);
    void chatReceived(QJsonObject message);

    void produced(QString producerId);
    void consumed(QString producerId, qint64 trackPtr); // Use qint64 for pointer
    void localVideotrackReady(qint64 trackPtr);
    void remoteVideotrackReady(QString pid, qint64 trackPtr);
    void chatSent(QJsonObject result);
    void chatHist(QJsonArray result);
    void groupsGot(QJsonArray groups);
    void onlineUsersGot(QJsonArray users);

    void errorOccurred(QString message);

private:
    void setPublishing(bool publishing);

private:
    RoomWorker* worker_{nullptr};
    QThread*    thread_{nullptr};

    bool joined_{false};
    QString roomId_, userId_;
    QVariantList videoDevices_, audioDevices_;
    bool publishing_ = false;
    bool isCreator_ = false;
};
