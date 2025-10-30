// MediaView.qml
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

    signal requestFullView(var source, string userId)

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 2
        spacing: 2

        Text { text: "User: " + root.userId; color: "white"; font.pixelSize: 12 }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            VideoOutput {
                id: videoOutput
                anchors.fill: parent
                visible: root.videoSource != null
                fillMode: VideoOutput.PreserveAspectFit // 화면 비율 유지

                Component.onCompleted: if (root.videoSource) root.videoSource.videoSink = videoOutput.videoSink

                Connections {
                    target: root
                    function onVideoSourceChanged() {
                        if (root.videoSource)
                            root.videoSource.videoSink = videoOutput.videoSink
                    }
                }
            }

            Rectangle {
                anchors.fill: parent
                color: "#333"
                visible: root.videoSource == null
                Text { anchors.centerIn: parent; text: "No Video"; color: "white" }
            }

            Slider {
                z: 1
                from: 0; to: 1
                value: root.audioRenderer ? root.audioRenderer.volume : 1
                onValueChanged: if (root.audioRenderer) root.audioRenderer.volume = value
            }

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    console.log("mouse event")
                    root.requestFullView(root.videoSource, root.userId)
                }
            }
        }
    }
}
