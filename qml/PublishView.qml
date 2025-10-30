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
        target: QmlRoomClient
        function onLocalVideotrackReady(trackPtr) {
            if (root.localVideoRenderer) {
                root.localVideoRenderer.flushAndClear()
                root.localVideoRenderer.safeDestroy()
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
            fillMode: VideoOutput.PreserveAspectFit // 화면 비율 유지
            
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
        model: [{ name: "(선택 안 함)", index: -1, isOpencv: false }].concat(QmlRoomClient.openCvCamlist)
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
        model: [{ name: "(선택 안 함)", index: -1 }].concat(QmlRoomClient.audioDevices)
        textRole: "name"
    }

    Button {
        id: publishButton
        text: QmlRoomClient.publishing ? "캠 종료" : "캠 시작"
        Layout.fillWidth: true
        highlighted: QmlRoomClient.publishing
        enabled: QmlRoomClient.publishing || videoDeviceCombo.currentIndex > 0

        onClicked: {
            if (QmlRoomClient.publishing) {
                QmlRoomClient.stopPublishing()
            } else {
                var videoDevice = videoDeviceCombo.model[videoDeviceCombo.currentIndex];
                var audioDevice = audioDeviceCombo.model[audioDeviceCombo.currentIndex];
                QmlRoomClient.startPublishing(videoDevice, audioDevice);
            }
        }
    }

    Component.onCompleted: {
        QmlRoomClient.refreshDevices()
    }
}