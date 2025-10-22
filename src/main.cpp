#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QtPlugin>
#include "qml_room_client.hpp"
#include "video_track_renderer.hpp"
#include "audio_track_renderer.hpp"

Q_IMPORT_PLUGIN(QWindowsMediaPlugin)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)
void myMessageHandler(QtMsgType type, const QMessageLogContext&, const QString &msg) {
    switch (type) {
        case QtDebugMsg:
            std::cout << "[DEBUG] " << msg.toUtf8().constData() << std::endl;
            break;
        case QtInfoMsg:
            std::cout << "[INFO]  " << msg.toUtf8().constData() << std::endl;
            break;
        case QtWarningMsg:
            std::cout << "[WARN]  " << msg.toUtf8().constData() << std::endl;
            break;
        case QtCriticalMsg:
            std::cerr << "[ERROR] " << msg.toUtf8().constData() << std::endl;
            break;
        case QtFatalMsg:
            std::cerr << "[FATAL] " << msg.toUtf8().constData() << std::endl;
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
