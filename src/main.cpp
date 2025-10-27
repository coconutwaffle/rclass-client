#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QtPlugin>
#include <QQuickStyle>
#include "qml_room_client.hpp"
#include "video_track_renderer.hpp"
#include "audio_track_renderer.hpp"
#include "log.hpp"

Q_IMPORT_PLUGIN(QWindowsMediaPlugin)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)
void myMessageHandler(QtMsgType type, const QMessageLogContext&, const QString &msg) {
    switch (type) {
        case QtDebugMsg:
            LOGI("DEBUG",  msg.toUtf8().constData());
            break;
        case QtInfoMsg:
            LOGI("INFO",  msg.toUtf8().constData());
            break;
        case QtWarningMsg:
            LOGI("WARN",  msg.toUtf8().constData());
            break;
        case QtCriticalMsg:
            LOGI("CRITICAL",  msg.toUtf8().constData());
            break;
        case QtFatalMsg:
            LOGI("FATAL",  msg.toUtf8().constData());
            abort();
    }
}

int main(int argc, char *argv[]) {
    qInstallMessageHandler(myMessageHandler);
    qDebug() << "Hello from Qt!";
    QGuiApplication app(argc, argv);
    
    qmlRegisterType<VideoTrackRenderer>("Coconut", 1, 0, "VideoTrackRenderer");
    qmlRegisterType<AudioTrackRenderer>("Coconut", 1, 0, "AudioTrackRenderer");
    qmlRegisterType<GroupListModel>("Coconut", 1, 0, "GroupListModel");
    QmlRoomClient* roomClient = new QmlRoomClient(&app);
    qmlRegisterSingletonInstance<QmlRoomClient>("Coconut", 1, 0, "QmlRoomClient", roomClient);

    QQmlApplicationEngine engine;
    engine.load(QUrl(QStringLiteral("qrc:/main.qml")));
    if (engine.rootObjects().isEmpty()) return -1;
    return app.exec();
}
