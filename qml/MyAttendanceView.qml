import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Item {
    id: root
    property int preferredWidth: 1280
    property int preferredHeight: 720
    property string title: "수업 목록"
    anchors.fill: parent
    property var myAttendanceResult: ({})
    property bool loading: false

    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        anchors.margins: 12

        // 헤더 영역
        RowLayout {
            Layout.fillWidth: true
            Label {
                text: "📘 내가 참여한 수업 목록"
                font.bold: true
                font.pointSize: 14
            }
            Item { Layout.fillWidth: true }
            Button {
                text: loading ? "로딩 중..." : "새로고침"
                enabled: !loading
                onClicked: {
                    loading = true
                    console.log("[QML] getMyAttendance 호출")
                    QmlRoomClient.getMyAttendance(30, 0, 0, 8000)
                }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: "#ddd" }

        // 결과 리스트
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            ListView {
                id: attendanceList
                width: parent.width
                model: ListModel { id: attendanceModel }

                delegate: Rectangle {
                    width: parent.width
                    height: 60
                    radius: 6
                    color: ListView.isCurrentItem ? "#e9f5ff" : "#ffffff"
                    border.color: "#ccc"
                    border.width: 1
                    anchors.margins: 4

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                text: room_info.class_name
                                font.bold: true
                            }
                            Label {
                                text: "시작: " + new Date(room_info.lesson_start).toLocaleString(Qt.locale())
                                      + " ~ 종료: " + new Date(room_info.lesson_end).toLocaleString(Qt.locale())
                                font.pointSize: 10
                                color: "#555"
                            }
                        }

                        Label {
                            text: result.status
                            color: result.status === "present" ? "green" :
                                   result.status === "absent" ? "red" : "orange"
                            font.bold: true
                            Layout.preferredWidth: 80
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            attendanceList.currentIndex = index
                            console.log("[QML] 세부 출석 보기:", JSON.stringify(model))
                            // 나중에 AttendancePopup 열도록 확장 가능
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: attendanceModel.count === 0
                  ? (loading ? "" : "📭 참여한 수업이 없습니다.")
                  : ""
            horizontalAlignment: Text.AlignHCenter
            color: "#666"
            visible: attendanceModel.count === 0
        }
    }

    // ✅ QmlRoomClient 시그널 연결
    Connections {
        target: QmlRoomClient

        function onMyAttendanceGot(result) {
            loading = false
            attendanceModel.clear()
            if (!result || !result.records) {
                console.warn("[QML] 빈 출결 결과 수신")
                return
            }
            for (let i = 0; i < result.records.length; ++i)
                attendanceModel.append(result.records[i])
            console.log(`[QML] ${result.records.length}개의 출결 기록 로드 완료`)
        }

        function onErrorCode(err) {
            loading = false
            console.error("[QML] Error:", JSON.stringify(err))
        }
    }

    Component.onCompleted: {
        // 자동으로 불러오기
        QmlRoomClient.getMyAttendance(30, 0, 0, 8000)
    }
}
