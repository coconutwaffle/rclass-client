#pragma once
#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QThread>
#include <objbase.h>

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
    Q_PROPERTY(QJsonArray groups READ groups NOTIFY groupsChanged)
public:
    explicit QmlRoomClient(QObject* parent=nullptr);
    ~QmlRoomClient();

    Q_INVOKABLE void join(const QString& roomId, const QString& userId);
    Q_INVOKABLE void leave();
    Q_INVOKABLE void startLocalVideo(int deviceIndex);
    Q_INVOKABLE void stopProducing(const QString& producerId);
    Q_INVOKABLE void consumeVideo(const QString& producerId, const QString& kind="video");
    Q_INVOKABLE void closeConsumer(const QString& consumerId);

    Q_INVOKABLE void chatSend(const QString& msg, const QString& mode="ALL", const QJsonArray& sendTo = {}, int timeoutMs=8000);
    Q_INVOKABLE void refreshGroups();
    Q_INVOKABLE void refreshOnline();

    bool joined() const { return joined_; }
    QString roomId() const { return roomId_; }
    QString userId() const { return userId_; }
    QJsonArray groups() const { return groups_; }

Q_SIGNALS:
    void chatHistory(int startSeq, int endSeq);
    void joinedChanged();
    void roomIdChanged();
    void userIdChanged();
    void groupsChanged();

    void transportStateChanged(QString kind, QString state);
    void chatReceived(QJsonObject message);
    void groupCreated(QJsonObject groupData);
    void groupEdited(QJsonObject groupData);
    void groupDeleted(int groupId);

    void produced(QString producerId);
    void consumed(QString producerId, QString consumerId, qint64 trackPtr); // Use qint64 for pointer
    void chatSent(QJsonObject result);
    void chatHist(QJsonArray result);
    void groupsGot(QJsonArray groups);
    void onlineUsersGot(QJsonArray users);

    void errorOccurred(QString message);

private:
    RoomWorker* worker_{nullptr};
    QThread*    thread_{nullptr};

    bool joined_{false};
    QString roomId_, userId_;
    QJsonArray groups_;
};
