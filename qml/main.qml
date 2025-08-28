import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Window 2.15
import QtQuick.Layouts 1.15
import Coconut 1.0

Rectangle {
    width: 1024
    height: 768

    ApplicationWindow {
        id: appWindow
        width: parent.width
        height: parent.height
        visible: true
        title: "Rclass Control"

        StackLayout {
            id: viewStack
            anchors.fill: parent
            currentIndex: RoomClient.joined ? 1 : 0

            LoginView { }
            MainView { }
        }

        Connections {
            target: RoomClient
            function onJoinedChanged() {
                viewStack.currentIndex = RoomClient.joined ? 1 : 0
            }
        }
    }
}
