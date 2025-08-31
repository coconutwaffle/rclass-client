import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import Coconut

ColumnLayout {
    id: root
    spacing: 10
    property var localVideoRenderer: null

    Component {
        id: rendererComponent
        VideoTrackRenderer {}
    }

    Connections {
        target: RoomClient
        function onlocalVideotrackReady(trackPtr) {
            if (root.localVideoRenderer) {
                root.localVideoRenderer.destroy()
                root.localVideoRenderer = null
            }

            if (trackPtr !== 0) {
                var renderer = rendererComponent.createObject(root);
                renderer.attachTrackFromPointer(trackPtr);
                root.localVideoRenderer = renderer;
            }
        }
    }

    Item {
        Layout.fillWidth: true
        Layout.preferredHeight: 180

        VideoOutput {
            id: qml_videooutput
            anchors.fill: parent
            visible: root.localVideoRenderer !== null
            
            property var renderer: root.localVideoRenderer
            onRendererChanged: {
                if (renderer) {
                    renderer.videoSink = qml_videooutput.videoSink
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            color: "#e0e0e0"
            border.color: "gray"
            visible: root.localVideoRenderer === null
            Label {
                anchors.centerIn: parent
                text: "Local Preview"
            }
        }
    }

    Label { text: "Video Device" }
    ComboBox {
        id: videoDeviceCombo
        Layout.fillWidth: true
        model: RoomClient.videoDevices
        textRole: "name"
        
        delegate: ItemDelegate {
            width: parent.width
            contentItem: Text {
                text: modelData.isOpencv ? "[OpenCV] " + modelData.name : modelData.name
                font.bold: modelData.isOpencv
            }
        }
    }

    Label { text: "Audio Device" }
    ComboBox {
        id: audioDeviceCombo
        Layout.fillWidth: true
        model: RoomClient.audioDevices
        textRole: "name"
    }

    Button {
        id: publishButton
        text: RoomClient.publishing ? "Stop Publishing" : "Start Publishing"
        Layout.fillWidth: true
        highlighted: RoomClient.publishing

        onClicked: {
            if (RoomClient.publishing) {
                RoomClient.stopPublishing()
            } else {
                var videoDevice = videoDeviceCombo.currentIndex >= 0 ? RoomClient.videoDevices[videoDeviceCombo.currentIndex] : { "index": -1, "isOpencv": false };
                var audioDevice = audioDeviceCombo.currentIndex >= 0 ? RoomClient.audioDevices[audioDeviceCombo.currentIndex] : { "index": -1 };
                RoomClient.startPublishing(videoDevice, audioDevice);
            }
        }
    }

    Component.onCompleted: {
        RoomClient.refreshDevices()
    }
}