import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Item {
    id: root
    property int preferredWidth: 1280
    property int preferredHeight: 720
    property string roomId
    property string lessonStart
    property string lessonEnd
    property string title: "수강생 출석 결과"

    property var attendanceResult: QmlRoomClient.attendanceResult

    Component.onCompleted: {
        console.log(`[RoomAttendanceView] Getting attendance for room: ${roomId}`)
        QmlRoomClient.getAttendanceResults(roomId, 8000)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: `<b>수업:</b> ${lessonStart} ~ ${lessonEnd}`
                font.pointSize: 14
                textFormat: Text.RichText
            }
            Item { Layout.fillWidth: true }
            Button {
                text: "새로고침"
                onClicked: QmlRoomClient.getAttendanceResults(roomId, 8000)
            }
        }

        AttendanceView {
            id: attendanceView
            Layout.fillWidth: true
            Layout.fillHeight: true
            editable: true
            attendanceResult: root.attendanceResult
            onEditRequested: (studentId, status, reason, guest) => {
                // Open the dialog instead of calling the update function directly
                editDialog.openWith(studentId, status, reason, guest)
            }
        }
    }

    // --- Edit Dialog (from original AttendancePopup) ---
    Dialog {
        id: editDialog
        title: "출결 수정"
        modal: true
        standardButtons: Dialog.Save | Dialog.Cancel
        implicitWidth: 420
        implicitHeight: 300

        property string targetStudentId: ""
        property bool targetGuest: false

        function openWith(id, status, reason, guest) {
            targetStudentId = id
            targetGuest = guest
            statusCombo.currentIndex = statusCombo.model.indexOf(status)
            reasonField.text = reason
            open()
        }

        contentItem: ColumnLayout {
            spacing: 14
            Label {
                text: "학생 ID: " + editDialog.targetStudentId
                font.bold: true
            }
            ComboBox {
                id: statusCombo
                Layout.fillWidth: true
                model: ["present", "late", "early_exit", "absent"]
            }
            TextArea {
                id: reasonField
                Layout.fillWidth: true
                Layout.preferredHeight: 80
                placeholderText: "사유 입력"
            }
        }

        onAccepted: {
            if (!root.roomId || targetStudentId === "") return
            QmlRoomClient.updateAttendanceResult(
                root.roomId,
                targetStudentId,
                statusCombo.currentText,
                reasonField.text,
                targetGuest
            )
        }
    }

    Connections {
        target: QmlRoomClient
        function onAttendanceResultsGot(result) {
            root.attendanceResult = result || {}
        }
        function onAttendanceUpdated(result) {
            console.log("[RoomAttendanceView] Attendance updated, reloading.", JSON.stringify(result))
            editDialog.close() // Close the dialog on success
            QmlRoomClient.getAttendanceResults(root.roomId, 8000)
        }
    }
}