#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include "qml_room_client.hpp"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    
    QmlRoomClient* roomClient = new QmlRoomClient(&app);
    qmlRegisterSingletonInstance<QmlRoomClient>("Coconut", 1, 0, "RoomClient", roomClient);

    QQmlApplicationEngine engine;
    engine.load(QUrl(QStringLiteral("qrc:/main.qml")));
    if (engine.rootObjects().isEmpty()) return -1;
    return app.exec();
}
