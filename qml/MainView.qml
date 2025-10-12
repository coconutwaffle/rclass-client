import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Rectangle {
    property int preferredWidth: 1280
    property int preferredHeight: 720

    width: preferredWidth
    height: preferredHeight
    color: "#e0e0e0"
    signal leaveRoom()
    SplitView {
        orientation: Qt.Horizontal
        anchors.fill: parent

        StackLayout {
            id: leftPane
            SplitView.fillWidth: true
            SplitView.fillHeight: true
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                GroupListModel { id: groupModel }

                GroupView {
                    id: groupViewer
                    groupModel: groupModel
                    anchors.fill: parent
                }
            }
            AttendanceView {
                    id: attendanceView
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    attendanceResult: QmlRoomClient.attendanceResult
            }
            Connections {
                target: QmlRoomClient
                function onAttendanceResultChanged() {
                    console.log("새 출석 결과 수신:", JSON.stringify(QmlRoomClient.attendanceResult, null, 2))
                    attendanceView.attendanceResult = QmlRoomClient.attendanceResult
                    leftPane.currentIndex = 1   // 0=groupPane, 1=attendanceView
                }
            }
        }
        ColumnLayout {
            id:rightPane
            // Use attached properties for SplitView
            SplitView.preferredWidth: 400
            SplitView.maximumWidth: 600
            SplitView.fillHeight: true

            PublishView {
                Layout.fillWidth: true
            }

            LessonControls {
                Layout.fillWidth: true
                client: QmlRoomClient
            }

            ChatView {
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
}
