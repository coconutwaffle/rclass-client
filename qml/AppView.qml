import QtQuick
import QtQuick.Layouts
import Coconut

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
