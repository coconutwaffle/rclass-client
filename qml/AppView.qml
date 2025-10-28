import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Frame {
    id: root
    //background: Rectangle { color: "#f0f0f0" }

    property int currentViewWidth: stackView.currentItem?.preferredWidth ?? 400
    property int currentViewHeight: stackView.currentItem?.preferredHeight ?? 300

    ColumnLayout {
        anchors.fill: parent
        Rectangle {
            id: header
            Layout.fillWidth: true; Layout.preferredHeight: 48; color: "#2d3748"
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                Button {
                    id: backButton
                    text: "‹ 뒤로"; visible: stackView.depth > 1; enabled: visible
                    onClicked: stackView.pop()
                }
                Label {
                    id: titleLabel
                    Layout.fillWidth: true
                    text: stackView.currentItem?.title || "로그인"
                    color: "white"; font.bold: true; horizontalAlignment: Text.AlignHCenter
                }
                Item { Layout.preferredWidth: backButton.width; visible: backButton.visible }
            }
        }
        StackView {
            id: stackView
            Layout.fillWidth: true; Layout.fillHeight: true
            initialItem: loginViewComponent
            focus: true
            Keys.onEscapePressed: { if (stackView.depth > 1) stackView.pop() }
            onCurrentItemChanged: {
                if (stackView.currentItem) {
                    root.currentViewWidth = stackView.currentItem.preferredWidth
                    root.currentViewHeight = stackView.currentItem.preferredHeight
                }
            }
        }
    }

    Component { id: loginViewComponent; LoginView { onOpenClass: stackView.push(classViewComponent); onOpenAttendance: stackView.push(myAttendanceViewComponent) } }
    Component { id: mainViewComponent; MainView { onLeaveRoom: { stackView.clear(); stackView.push(loginViewComponent) } } }
    Component { id: myAttendanceViewComponent; MyAttendanceView {} }

    Component {
        id: classViewComponent
        ClassView {
            onShowRoomList: (classId, className) => {
                stackView.push(roomListViewComponent, { "classId": classId, "className": className })
            }
        }
    }
    Component {
        id: roomListViewComponent
        RoomListView {
            onShowRoomAttendance: (roomId, start, end) => {
                stackView.push(roomAttendanceViewComponent, { 
                    "roomId": roomId, 
                    "lessonStart": start,
                    "lessonEnd": end
                })
            }
        }
    }
    Component { id: roomAttendanceViewComponent; RoomAttendanceView {} }

    Connections {
        target: QmlRoomClient
        function onJoinedChanged() {
            if (QmlRoomClient.joined) { stackView.clear(); stackView.push(mainViewComponent) } 
            else { stackView.clear(); stackView.push(loginViewComponent) }
        }
    }
}
