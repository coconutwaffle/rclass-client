import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Displays a list of attendance cards for all students
ScrollView {
    id: root
    property var attendanceResult: ({}) // QmlRoomClient.attendanceResult 바인딩

    readonly property var studentIds: attendanceResult.results ? Object.keys(attendanceResult.results) : []

    function formatTime(timestamp) {
        if (!timestamp || timestamp === 0) return "N/A";
        var d = new Date(timestamp);
        return d.toLocaleTimeString(Qt.locale(), "hh:mm:ss");
    }

    ColumnLayout {
        width: root.width
        spacing: 15

        // Header
        RowLayout {
            Label { text: "<b>수업 시작:</b> " + formatTime(attendanceResult.lesson_start) }
            Item { Layout.fillWidth: true }
            Label { text: "<b>수업 종료:</b> " + formatTime(attendanceResult.lesson_end) }
        }

        // Student List
        Repeater {
            model: studentIds
            delegate: StudentAttendanceCard {
                studentId: modelData
                attendanceResult: root.attendanceResult
                Layout.fillWidth: true
            }
        }
    }
}
