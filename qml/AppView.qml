import QtQuick
import QtQuick.Layouts
import Coconut

Item {
    property alias currentView: viewLoader.item
    id: root
    // 뷰 상태: "login", "main", "class"
    property string viewState: "login"

    Loader {
        id: viewLoader
        anchors.fill: parent
        sourceComponent: {
            switch (root.viewState) {
                case "login": return loginViewComponent
                case "main":  return mainViewComponent
                case "class": return classViewComponent
                default: return loginViewComponent
            }
        }
    }

    Component {
        id: loginViewComponent
        LoginView {
            onOpenClass: root.viewState = "class"
        }
    }

    Component {
        id: mainViewComponent
        MainView {
            onLeaveRoom: root.viewState = "login"
        }
    }

    Component {
        id: classViewComponent
        ClassView {
            onBackToLogin: root.viewState = "login"
        }
    }

    Connections {
        target: QmlRoomClient
        function onJoinedChanged() {
            root.viewState = QmlRoomClient.joined ? "main" : "login"
        }
    }
}
