#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include "qml_room_client.hpp"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    auto room = new QmlRoomClient(&app);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("room", room);
    engine.load(QUrl(QStringLiteral("qrc:/main.qml")));
    if (engine.rootObjects().isEmpty()) return -1;
    return app.exec();
}
