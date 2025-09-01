import QtQuick
import QtQuick.Layouts
import Coconut

Item {
    property alias currentView: viewLoader.item

    Loader {
        id: viewLoader
        anchors.fill: parent
        sourceComponent: QmlRoomClient.joined ? mainViewComponent : loginViewComponent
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
        target: QmlRoomClient
        function onJoinedChanged() {
            viewLoader.sourceComponent = QmlRoomClient.joined ? mainViewComponent : loginViewComponent
        }
    }
}
