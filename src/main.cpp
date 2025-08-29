#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QtPlugin>
#include "qml_room_client.hpp"
#include "video_track_renderer.hpp"

Q_IMPORT_PLUGIN(QWindowsMediaPlugin)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    
    qmlRegisterType<VideoTrackRenderer>("Coconut", 1, 0, "VideoTrackRenderer");

    QmlRoomClient* roomClient = new QmlRoomClient(&app);
    qmlRegisterSingletonInstance<QmlRoomClient>("Coconut", 1, 0, "RoomClient", roomClient);

    QQmlApplicationEngine engine;
    engine.load(QUrl(QStringLiteral("qrc:/main.qml")));
    if (engine.rootObjects().isEmpty()) return -1;
    return app.exec();
}
