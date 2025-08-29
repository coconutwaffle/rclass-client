import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: root
    width: 200
    height: 180
    color: "black"
    border.color: "gray"
    border.width: 1

    property string groupId: ""
    property string userId: ""
    property string videoId: ""
    property string audioId: ""

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 2
        spacing: 2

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
        Text {
            text: "Video: " + root.videoId
            color: "white"
            font.pixelSize: 9
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
        Text {
            text: "Audio: " + root.audioId
            color: "white"
            font.pixelSize: 9
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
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
