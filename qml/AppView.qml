import QtQuick
import QtQuick.Layouts
import Coconut

Item {
    id: root
    property alias currentView: viewLoader.item

    // 뷰 상태: "login", "main", "class", "attendance"
    property string viewState: "login"

    Loader {
        id: viewLoader
        anchors.fill: parent
        sourceComponent: {
            switch (root.viewState) {
                case "login": return loginViewComponent
                case "main": return mainViewComponent
                case "class": return classViewComponent
                case "attendance": return attendanceViewComponent
                default: return loginViewComponent
            }
        }
    }

    // --- Login 화면 ---
    Component {
        id: loginViewComponent
        LoginView {
            onOpenClass: root.viewState = "class"
            onOpenAttendance: root.viewState = "attendance"
        }
    }

    // --- Main 화면 ---
    Component {
        id: mainViewComponent
        MainView {
            onLeaveRoom: root.viewState = "login"
        }
    }

    // --- Class 관리 화면 ---
    Component {
        id: classViewComponent
        ClassView {
            onBackToLogin: root.viewState = "login"
        }
    }

    // --- 내 출결 보기 화면 ---
    Component {
        id: attendanceViewComponent
        MyAttendanceView {
            // 뒤로가기 (로그인 화면으로)
            // 필요 시 ClassView로도 이동 가능
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 12
                width: 100
                height: 40
                color: "#2b6cb0"
                radius: 6

                Text {
                    anchors.centerIn: parent
                    text: "뒤로가기"
                    color: "white"
                    font.bold: true
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.viewState = "login"
                    cursorShape: Qt.PointingHandCursor
                }
            }
        }
    }

    // --- QmlRoomClient 상태에 따라 자동 전환 ---
    Connections {
        target: QmlRoomClient
        function onJoinedChanged() {
            // 강제 방 참가 시 MainView로 전환
            root.viewState = QmlRoomClient.joined ? "main" : "login"
        }
    }
}
