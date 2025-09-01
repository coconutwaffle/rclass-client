import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia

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
    property var videoSource: null
    property var audioRenderer: null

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
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            VideoOutput {
                id: videoOutput
                anchors.fill: parent
                visible: root.videoSource != null
                
                Component.onCompleted: {
                    if (root.videoSource) {
                        root.videoSource.videoSink = videoOutput.videoSink
                    }
                }
                Connections {
                    target: root
                    function onVideoSourceChanged() {
                        if (root.videoSource) {
                            root.videoSource.videoSink = videoOutput.videoSink
                        }
                    }
                }
            }

            Rectangle {
                anchors.fill: parent
                color: "#333"
                visible: root.videoSource == null
                Text {
                    anchors.centerIn: parent
                    text: "Video Stream"
                    color: "white"
                }
            }
            Slider {
                from: 0; to: 1
                value: root.audioRenderer ? root.audioRenderer.volume : 1
                onValueChanged: if (root.audioRenderer) root.audioRenderer.volume = value
            }
        }
    }
}
