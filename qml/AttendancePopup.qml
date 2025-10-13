// AttendancePopup.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Dialog {
    id: popup
    title: "출석 결과"
    modal: true
    standardButtons: Dialog.Close

    property bool editable: true
    property string classId: ""
    property string className: ""
    property var attendanceResult: ({})
    width: 1100
    height: 700

    Rectangle {
        anchors.fill: parent
        color: "#fafafa"
        radius: 8
        border.color: "#cccccc"
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 12

            // === 왼쪽: 수업 목록 ===
            Frame {
                Layout.preferredWidth: 360
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    Label {
                        text: "📅 " + className + " — 수업 목록"
                        font.bold: true
                        font.pointSize: 12
                    }

                    ListView {
                        id: roomList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: ListModel { id: roomModel }

                        property int limit: 20
                        property int offset: 0
                        property bool loading: false
                        property bool allLoaded: false

                        onContentYChanged: {
                            if (!loading && !allLoaded &&
                                contentY + height >= contentHeight - 200) {
                                loadMore()
                            }
                        }

                        function loadMore() {
                            if (!popup.classId || popup.classId.length === 0)
                                return
                            loading = true
                            console.log(`[Popup] loadMore: offset=${offset}, limit=${limit}`)
                            QmlRoomClient.listRoomsByClass(popup.classId, limit, offset, 8000)
                        }

                        delegate: Rectangle {
                            width: parent.width
                            height: 60
                            radius: 4
                            border.width: 1
                            border.color: ListView.isCurrentItem ? "#007acc" : "#ccc"
                            color: ListView.isCurrentItem ? "#e6f3ff" : "white"

                            property string startText: {
                                if (!lesson_start) return "—"
                                const d = new Date(lesson_start)
                                return Qt.formatDateTime(d, "yyyy.MM.dd hh:mm")
                            }
                            property string endText: {
                                if (!lesson_end) return "—"
                                const d = new Date(lesson_end)
                                return Qt.formatDateTime(d, "hh:mm")
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 4

                                Text {
                                    text: startText + " ~ " + endText
                                    font.bold: true
                                    font.pointSize: 10
                                    color: "#333"
                                }

                                Text {
                                    text: status === "ended" ? "완료됨"
                                         : status === "active" ? "진행 중"
                                         : status
                                    color: status === "ended" ? "#888" : "#007acc"
                                    font.pointSize: 9
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    roomList.currentIndex = index
                                    console.log("[Popup] 출석 결과 요청:", room_id)
                                    QmlRoomClient.getAttendanceResults(room_id, 8000)
                                }
                            }
                        }

                        footer: Rectangle {
                            width: parent.width
                            height: roomList.loading ? 40 : 0
                            visible: roomList.loading
                            color: "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: roomList.allLoaded
                                      ? "모든 수업을 불러왔습니다"
                                      : "불러오는 중..."
                                color: "#777"
                                font.pointSize: 10
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: "#ddd"
                    }

                    Button {
                        text: "🔄 새로고침"
                        Layout.fillWidth: true
                        onClicked: {
                            if (popup.classId && popup.classId.length > 0) {
                                console.log("[Popup] Room list reload:", popup.classId)
                                roomModel.clear()
                                roomList.offset = 0
                                roomList.allLoaded = false
                                roomList.loadMore()
                            }
                        }
                    }
                }
            }

            // === 오른쪽: 출석 결과 ===
            Frame {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        height: 40
                        color: "#e9f2ff"
                        radius: 4
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 8

                            Label {
                                text: "🧾 현재 선택된 수업:"
                                font.bold: true
                            }
                            Label {
                                text: roomList.currentIndex >= 0
                                      ? roomModel.get(roomList.currentIndex).lesson_start
                                            ? Qt.formatDateTime(
                                                new Date(roomModel.get(roomList.currentIndex).lesson_start),
                                                "yyyy.MM.dd hh:mm"
                                              ) + " ~ " +
                                              Qt.formatDateTime(
                                                new Date(roomModel.get(roomList.currentIndex).lesson_end),
                                                "hh:mm"
                                              )
                                            : "(시간 정보 없음)"
                                      : "없음"
                            }

                            Item { Layout.fillWidth: true }

                            Label {
                                text: editable ? "편집 가능" : "읽기 전용"
                                color: editable ? "green" : "gray"
                            }
                        }
                    }

                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        AttendanceView {
                            id: attendanceView
                            width: parent.width
                            attendanceResult: popup.attendanceResult
                            editable: popup.editable
                        }
                    }
                }
            }
        }
    }

    // === QmlRoomClient 시그널 연결 ===
    Connections {
        target: QmlRoomClient

        function onListRoomsGot(result) {
            if (!roomList.loading) return
            roomList.loading = false

            const newData = result?.data ?? []
            console.log(`[Popup] onListRoomsGot: got ${newData.length} items (offset=${roomList.offset})`)

            if (newData.length > 0) {
                for (let i = 0; i < newData.length; ++i)
                    roomModel.append(newData[i])
                roomList.offset += newData.length
            } else {
                roomList.allLoaded = true
            }
        }

        function onAttendanceResultsGot(result) {
            if (!result) {
                console.warn("[Popup] Empty attendance result")
                popup.attendanceResult = {}
                return
            }
            // ✅ room_id가 없으면 현재 선택된 room의 ID를 주입
            if (!result.room_id && roomList.currentIndex >= 0) {
                result.room_id = roomModel.get(roomList.currentIndex).room_id
                console.log("[Popup] Injected room_id:", result.room_id)
            }
            console.log("[Popup] Attendance results received:", JSON.stringify(result))
            popup.attendanceResult = result
        }

        function onAttendanceUpdated(result) {
            console.log("[Popup] Attendance updated:", JSON.stringify(result))
            editDialog.close()
            if (popup.attendanceResult.room_id)
                QmlRoomClient.getAttendanceResults(popup.attendanceResult.room_id, 8000)
        }
    }

    // === AttendanceView 시그널 수신 (학생 수정 요청) ===
    Connections {
        target: attendanceView
        function onEditRequested(studentId, status, reason, guest) {
            console.log("EditRequested: " + studentId)
            editDialog.openWith(studentId, status, reason, guest)
        }
    }

    // === 출결 수정 다이얼로그 ===
    Dialog {
        id: editDialog
        title: "출결 수정"
        modal: true
        standardButtons: Dialog.Save | Dialog.Cancel

        // 🔹 자동 크기 조정 (내용 + 버튼)
        implicitWidth: Math.max(contentItem.implicitWidth + 64, 420)
        implicitHeight: contentItem.implicitHeight + 60

        property string targetStudentId: ""
        property string targetStatus: ""
        property string targetReason: ""
        property bool targetGuest: false

        function openWith(id, status, reason, guest) {
            targetStudentId = id
            targetStatus = status
            targetReason = reason
            targetGuest = guest
            open()
        }

        contentItem: ColumnLayout {
            id: layout
            anchors.fill: parent
            anchors.margins: 24   // 🔹 여백 늘림
            spacing: 14           // 🔹 간격 여유 있게
            Rectangle {
                color: "transparent"
                height: 8
                Layout.fillWidth: true
            }
            Label {
                text: "학생 ID: " + editDialog.targetStudentId
                font.bold: true
                font.pixelSize: 15
                color: "#333"
                Layout.fillWidth: true
            }

            ComboBox {
                id: statusCombo
                Layout.fillWidth: true
                model: ["present", "late", "early_exit", "absent"]
                currentIndex: model.indexOf(editDialog.targetStatus)
            }

            TextArea {
                id: reasonField
                Layout.fillWidth: true
                Layout.preferredHeight: 60     // 🔹 여러 줄 입력 지원
                wrapMode: TextEdit.Wrap
                placeholderText: "사유 입력"
                text: editDialog.targetReason
            }

            Item { Layout.fillHeight: true; height: 16 }
        }

        onAccepted: {
            if (!popup.attendanceResult.room_id || targetStudentId === "")
                return console.warn("[Popup] Invalid update request")
            
            QmlRoomClient.updateAttendanceResult(
                popup.attendanceResult.room_id,
                targetStudentId,
                statusCombo.currentText,
                reasonField.text,
                targetGuest
            )
        }
    }


    // === 팝업 열릴 때 자동 로드 ===
    onOpened: {
        if (popup.classId && popup.classId.length > 0) {
            console.log("[Popup] Auto-loading rooms for class:", popup.classId)
            roomModel.clear()
            roomList.offset = 0
            roomList.allLoaded = false
            roomList.loadMore()
        }
    }
}
