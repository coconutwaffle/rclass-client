import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    width: 200
    height: 180
    color: "black"
    border.color: "gray"
    border.width: 1

    property string groupId: ""
    property string userId: ""
    property string producerId: ""

    Column {
        anchors.fill: parent
        anchors.margins: 4
        spacing: 4

        Text {
            text: "Group: " + root.groupId
            color: "white"
            font.pixelSize: 12
        }
        Text {
            text: "User: " + root.userId
            color: "white"
            font.pixelSize: 12
        }
        Rectangle {
            width: parent.width
            height: 120
            color: "#333"
            // 추후 VideoOutput 컴포넌트가 위치할 곳
            Text {
                anchors.centerIn: parent
                text: "Video Stream"
                color: "white"
            }
        }
    }
}
