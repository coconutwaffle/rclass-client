import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Rectangle {
    id: root
    property int preferredWidth: 400
    property int preferredHeight: 300

    // 모드 전환: 0=로그인, 1=룸 가입
    property int mode: 0
    readonly property bool isLoginMode: mode === 0
    readonly property bool isJoinMode: mode === 1

    signal openClass()

    width: preferredWidth
    height: preferredHeight
    color: "#f0f0f0"

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        // 상단 전환 탭
        TabBar {
            id: tabBar
            Layout.fillWidth: true
            currentIndex: root.mode
            onCurrentIndexChanged: {
                root.mode = currentIndex
                if (QmlRoomClient && QmlRoomClient.clearError)
                    QmlRoomClient.clearError()
            }

            TabButton { text: "로그인" }
            TabButton { text: "룸 가입" }
        }

        // 본문
        StackLayout {
            id: stack
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabBar.currentIndex

            // --- 로그인 탭 ---
            Item {
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 10

                    // 로그인 상태 표시
                    RowLayout {
                        Layout.fillWidth: true
                        visible: QmlRoomClient.loggedIn
                        spacing: 6
                        Label { text: "로그인됨:" }
                        Label { text: QmlRoomClient.loggedInID }
                    }

                    TextField {
                        id: loginUserField
                        placeholderText: "아이디 또는 이메일"
                        Layout.fillWidth: true
                        enabled: !QmlRoomClient.loggingIn
                        text: ""
                        focus: true
                        visible: !QmlRoomClient.loggedIn
                        Keys.onReturnPressed: loginButton.clicked()
                        Keys.onEnterPressed: loginButton.clicked()
                    }

                    TextField {
                        id: loginPasswordField
                        placeholderText: "비밀번호"
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        enabled: !QmlRoomClient.loggingIn
                        text: ""
                        visible: !QmlRoomClient.loggedIn
                        Keys.onReturnPressed: loginButton.clicked()
                        Keys.onEnterPressed: loginButton.clicked()
                    }

                    Button {
                        id: loginButton
                        Layout.fillWidth: true
                        text: QmlRoomClient.loggingIn ? "로그인 중..." : "로그인"
                        enabled: !QmlRoomClient.loggingIn && loginUserField.text && loginPasswordField.text
                        visible: !QmlRoomClient.loggedIn
                        onClicked: {
                            if (QmlRoomClient && QmlRoomClient.login) {
                                QmlRoomClient.clearError()
                                QmlRoomClient.login(loginUserField.text, loginPasswordField.text)
                            }
                        }
                    }

                    // 로그인 성공 시 자동으로 룸 가입 탭으로 전환 (선택)
                    Connections {
                        target: QmlRoomClient
                        // function onLoggedInChanged() {
                        //     if (QmlRoomClient.loggedIn) {
                        //         root.mode = 1
                        //     }
                        // }
                    }
                    Button {
                        id: classButton
                        Layout.fillWidth: true
                        text: "Class 관리"
                        visible: QmlRoomClient.loggedIn
                        onClicked: root.openClass()
                    }

                    // 에러 표시
                    Text {
                        Layout.fillWidth: true
                        text: QmlRoomClient.lastError
                        color: "red"
                        wrapMode: Text.WordWrap
                        visible: text.length > 0
                    }
                }
            }

            // --- 룸 가입 탭 ---
            Item {
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 10

                    TextField {
                        id: roomIdField
                        placeholderText: "Room ID"
                        Layout.fillWidth: true
                        enabled: !QmlRoomClient.joining
                        text: "default-room"
                        Keys.onReturnPressed: joinButton.clicked()
                        Keys.onEnterPressed: joinButton.clicked()
                    }

                    TextField {
                        id: userIdField
                        placeholderText: "User ID"
                        Layout.fillWidth: true
                        enabled: !QmlRoomClient.joining
                        text: "qml-user"
                        Keys.onReturnPressed: joinButton.clicked()
                        Keys.onEnterPressed: joinButton.clicked()
                    }

                    Button {
                        id: joinButton
                        Layout.fillWidth: true
                        text: QmlRoomClient.joining ? "Joining..." : "Join"
                        enabled: !QmlRoomClient.joining && roomIdField.text && userIdField.text
                        onClicked: {
                            if (QmlRoomClient && QmlRoomClient.join) {
                                QmlRoomClient.clearError()
                                QmlRoomClient.join(roomIdField.text, userIdField.text)
                            }
                        }
                    }

                    // 가입 상태/정보 표시
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        visible: QmlRoomClient.joined
                        Label { text: "Joined:" }
                        Label { text: QmlRoomClient.roomId }
                        Label { text: "(" + QmlRoomClient.userId + ")" }
                    }

                    // 에러 표시
                    Text {
                        Layout.fillWidth: true
                        text: QmlRoomClient.lastError
                        color: "red"
                        wrapMode: Text.WordWrap
                        visible: text.length > 0
                    }
                }
            }
        }

        // 글로벌 Busy 표시 (선택)
        BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            running: QmlRoomClient.loggingIn || QmlRoomClient.joining
            visible: running
        }
    }
}
