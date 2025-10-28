import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Rectangle {
    id: root
    property int preferredWidth: 400
    property int preferredHeight: 300
    property string title: "로그인/수업참여"

    // 모드 전환: 0=로그인, 1=룸 가입
    property int mode: 0
    readonly property bool isLoginMode: mode === 0
    readonly property bool isJoinMode: mode === 1

    // Workaround for sticky loggingIn/joining property on error
    readonly property bool loginInProgress: QmlRoomClient.loggingIn && QmlRoomClient.lastError.length === 0
    readonly property bool joinInProgress: QmlRoomClient.joining && QmlRoomClient.lastError.length === 0

    // 외부 신호
    signal openClass()
    signal openAttendance()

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
            TabButton { text: "수업 참여" }
        }

        // 본문
        StackLayout {
            id: stack
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabBar.currentIndex

            // --- 로그인 탭 ---
            Item {
                id: loginTab
                property bool signUpMode: false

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
                        placeholderText: "아이디"
                        Layout.fillWidth: true
                        enabled: !loginInProgress
                        visible: !QmlRoomClient.loggedIn
                        Keys.onReturnPressed: loginButton.clicked()
                        Keys.onEnterPressed: loginButton.clicked()
                    }

                    TextField {
                        id: nameField
                        placeholderText: "이름"
                        Layout.fillWidth: true
                        enabled: !loginInProgress
                        visible: !QmlRoomClient.loggedIn && loginTab.signUpMode
                        Keys.onReturnPressed: loginButton.clicked()
                        Keys.onEnterPressed: loginButton.clicked()
                    }

                    TextField {
                        id: loginPasswordField
                        placeholderText: "비밀번호"
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        enabled: !loginInProgress
                        visible: !QmlRoomClient.loggedIn
                        Keys.onReturnPressed: loginButton.clicked()
                        Keys.onEnterPressed: loginButton.clicked()
                    }

                    Button {
                        id: loginButton
                        Layout.fillWidth: true
                        text: loginTab.signUpMode ? (loginInProgress ? "가입 중..." : "회원가입") : (loginInProgress ? "로그인 중..." : "로그인")
                        enabled: !loginInProgress && loginUserField.text && loginPasswordField.text && (loginTab.signUpMode ? nameField.text : true)
                        visible: !QmlRoomClient.loggedIn
                        onClicked: {
                            if (QmlRoomClient) {
                                QmlRoomClient.clearError()
                                if (loginTab.signUpMode) {
                                    var result = QmlRoomClient.creatAccount(loginUserField.text, nameField.text, loginPasswordField.text)
                                    if (result && result.ok) {
                                        QmlRoomClient.login(loginUserField.text, loginPasswordField.text)
                                    }
                                } else {
                                    QmlRoomClient.login(loginUserField.text, loginPasswordField.text)
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: !QmlRoomClient.loggedIn
                        spacing: 4
                        Label {
                            text: loginTab.signUpMode ? "이미 계정이 있으신가요?" : "계정이 없으신가요?"
                        }
                        Label {
                            text: loginTab.signUpMode ? " 로그인" : " 회원가입"
                            color: "blue"
                            font.underline: true
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    loginTab.signUpMode = !loginTab.signUpMode
                                    QmlRoomClient.clearError()
                                }
                            }
                        }
                    }

                    // 로그인 후 관리 버튼들
                    Button {
                        id: classButton
                        Layout.fillWidth: true
                        text: "📚 수업 관리"
                        visible: QmlRoomClient.loggedIn
                        onClicked: root.openClass()
                    }

                    Button {
                        id: attendanceButton
                        Layout.fillWidth: true
                        text: "🧾 내 출결 보기"
                        visible: QmlRoomClient.loggedIn
                        onClicked: {
                            console.log("[LoginView] 내 출결 보기 클릭됨")
                            root.openAttendance()
                        }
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
                        placeholderText: "수업 이름"
                        Layout.fillWidth: true
                        enabled: !joinInProgress
                        text: "종합프로젝트 설계"
                        Keys.onReturnPressed: joinButton.clicked()
                        Keys.onEnterPressed: joinButton.clicked()
                    }

                    TextField {
                        id: userIdField
                        placeholderText: "표시될 이름"
                        Layout.fillWidth: true
                        enabled: !joinInProgress
                        text: "학생1"
                        Keys.onReturnPressed: joinButton.clicked()
                        Keys.onEnterPressed: joinButton.clicked()
                    }

                    Button {
                        id: joinButton
                        Layout.fillWidth: true
                        text: joinInProgress ? "참여 중..." : "참여하기"
                        enabled: !joinInProgress && roomIdField.text && userIdField.text
                        onClicked: {
                            if (QmlRoomClient && QmlRoomClient.join) {
                                QmlRoomClient.clearError()
                                QmlRoomClient.join(roomIdField.text, userIdField.text)
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        visible: QmlRoomClient.joined
                        Label { text: "Joined:" }
                        Label { text: QmlRoomClient.roomId }
                        Label { text: "(" + QmlRoomClient.userId + ")" }
                    }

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

        BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            running: loginInProgress || joinInProgress
            visible: running
        }
    }
}