import QtQuick 2.15
import QtQuick.Layouts 1.15
import Coconut 1.0

Item {
    property alias currentView: viewLoader.item

    Loader {
        id: viewLoader
        anchors.fill: parent
        sourceComponent: RoomClient.joined ? mainViewComponent : loginViewComponent
    }

    Component {
        id: loginViewComponent
        LoginView {}
    }

    Component {
        id: mainViewComponent
        MainView {}
    }

    Connections {
        target: RoomClient
        function onJoinedChanged() {
            viewLoader.sourceComponent = RoomClient.joined ? mainViewComponent : loginViewComponent
        }
    }
}
