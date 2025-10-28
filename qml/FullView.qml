// fullView.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import Coconut


Rectangle {
    visible: hasFullView
    color: "black"
    z: 10
    opacity: visible ? 1.0 : 0.0

    Behavior on opacity { NumberAnimation { duration: 200 } }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Text {
                id: fullName
                text: eventLinter.focusedDelegate && eventLinter.focusedDelegate.mediaView
                    ? "User: " + eventLinter.focusedDelegate.mediaView.userId
                    : ""
                color: "white"
                font.pixelSize: 18
            }
            Button {
                id: fullPlayButton
                text: eventLinter.focusedDelegate
                    ? (eventLinter.focusedDelegate.playing ? "Stop" : "Play")
                    : "Play"
                Layout.alignment: Qt.AlignRight
                onClicked: eventLinter.togglePlay()
            }
            Button {
                text: "닫기"
                Layout.alignment: Qt.AlignRight
                onClicked: eventLinter.focusDelegate(null)
            }
        }

        VideoOutput {
            id: enlargedVideo
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: hasFullView
            fillMode: VideoOutput.PreserveAspectFit // 화면 비율 유지
            Component.onCompleted: eventLinter.fullRenderer.videoSink = enlargedVideo.videoSink
        }

        Rectangle {
            id: placeholderRect
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#444"
            visible: !enlargedVideo.visible
            Text {
                anchors.centerIn: parent
                text: "비디오 없음"
                color: "white"
            }
        }
    }
}