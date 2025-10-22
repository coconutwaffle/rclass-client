import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Item {
    id: root
    property int preferredWidth: 1280
    property int preferredHeight: 720
    property string classId
    property string className
    property string title: "수업 기록 보기"

    signal showRoomAttendance(string roomId, string lessonStart, string lessonEnd)

    Component.onCompleted: {
        console.log(`[RoomListView] Listing rooms for class: ${className} (${classId})`)
        roomList.loadMore()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Label {
            text: `<b>${className}</b>: 수업 기록`
            font.pointSize: 14
            textFormat: Text.RichText
        }

        ListView {
            id: roomList
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: ListModel { id: roomModel }
            clip: true
            
            property int limit: 30
            property int offset: 0
            property bool loading: false
            property bool allLoaded: false

            function loadMore() {
                if (!root.classId || loading || allLoaded) return
                loading = true
                QmlRoomClient.listRoomsByClass(root.classId, limit, offset, 8000)
            }

            delegate: Rectangle {
                width: roomList.width
                height: 60 // Reverted height
                border.width: 1
                border.color: ListView.isCurrentItem ? "#007acc" : "#ccc"
                color: ListView.isCurrentItem ? "#e6f3ff" : "white"

                property string startText: Qt.formatDateTime(new Date(lesson_start), "yyyy.MM.dd hh:mm")
                property string endText: Qt.formatDateTime(new Date(lesson_end), "hh:mm")

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 12
                    
                    Text { text: startText + " ~ " + endText; font.bold: true }
                    Text { text: "상태: " + status }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: "자세히 보기"
                        onClicked: {
                            roomList.currentIndex = index
                            root.showRoomAttendance(room_id, startText, endText)
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        roomList.currentIndex = index
                        root.showRoomAttendance(room_id, startText, endText)
                    }
                }
            }
        }
    }

    Connections {
        target: QmlRoomClient
        function onListRoomsGot(result) {
            if (!roomList.loading) return
            roomList.loading = false
            const newData = result?.data ?? []
            if (newData.length > 0) {
                for (let i = 0; i < newData.length; ++i) {
                    roomModel.append(newData[i])
                }
                roomList.offset += newData.length
            } else {
                roomList.allLoaded = true
            }
        }
    }
}
