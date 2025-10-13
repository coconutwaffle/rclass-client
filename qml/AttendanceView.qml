//AttendanceView.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Displays a list of attendance cards for all students
ScrollView {
    id: root
    property var attendanceResult: ({}) // 바인딩됨: QmlRoomClient.attendanceResult or local var
    property bool editable: false
    property var studentIds: (
        attendanceResult && attendanceResult.results
            ? Object.keys(attendanceResult.results)
            : []
    )
    signal editRequested(string studentId, string status, string reason, bool guest)

    function formatTime(ts) {
        if (!ts || ts === 0) return "N/A"
        let d = new Date(ts)
        return d.toLocaleTimeString(Qt.locale(), "hh:mm:ss")
    }

    ColumnLayout {
        width: root.width
        spacing: 15

        // === Header ===
        RowLayout {
            Label {
                text: "<b>수업 시작:</b> " + formatTime(
                    attendanceResult && attendanceResult.lesson_start
                        ? attendanceResult.lesson_start
                        : 0
                )
                textFormat: Text.RichText
            }
            Item { Layout.fillWidth: true }
            Label {
                text: "<b>수업 종료:</b> " + formatTime(
                    attendanceResult && attendanceResult.lesson_end
                        ? attendanceResult.lesson_end
                        : 0
                )
                textFormat: Text.RichText
            }
        }

        // === Student List ===
        Repeater {
            model: studentIds
            delegate: StudentAttendanceCard {
                studentId: modelData
                attendanceResult: root.attendanceResult
                editable: root.editable
                Layout.fillWidth: true
                
                onEditRequested: function(studentId, status, reason, guest) {
                    console.log("AttendanceView: editRequested → " + studentId)
                    root.editRequested(studentId, status, reason, guest)
                }
            }
        }

        // === Empty state ===
        Label {
            visible: studentIds.length === 0
            text: "출석 데이터가 없습니다."
            color: "#666"
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
            font.italic: true
        }
    }
}
