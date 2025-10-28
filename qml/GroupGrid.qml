// GroupGrid.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import Coconut

Rectangle {
    color: "#202020"
    property alias gridView: grid
    
    Behavior on height { NumberAnimation { duration: 250; easing.type: Easing.InOutQuad } }

    GridView {
        id: grid
        anchors.fill: parent
        anchors.margins: 4
        cellWidth: 210
        cellHeight: 190
        model: groupModel
        flow: GridView.LeftToRight
        flickableDirection: Flickable.VerticalFlick
        clip: true

        delegate: Rectangle {
            id: delegateItem
            property alias mediaViewRef: mediaView
            width: 200
            height: 180
            property bool isFullView: false
            property alias playButton: consumeButton
            property bool playing: consumeButton.playing

            function togglePlay() {
                consumeButton.clicked()
            }

            MediaView {
                id: mediaView
                anchors.fill: parent
                groupId: model.groupId
                userId: model.clientId
                videoId: model.video_id
                audioId: model.audio_id

                onRequestFullView: eventLinter.focusDelegate(delegateItem)
            }

            onIsFullViewChanged: {
                if (isFullView) {
                    if (mediaView.videoId && trackPtrMap[mediaView.videoId] !== undefined) {
                        eventLinter.fullRenderer.attachTrackFromPointer(trackPtrMap[mediaView.videoId])
                    }
                } else {
                    if (eventLinter.fullRenderer) {
                        eventLinter.fullRenderer.detachTrack()
                    }
                }
            }

            Button {
                id: consumeButton
                property bool playing: false
                text: playing ? "Stop" : "Play"
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter

                onClicked: {
                    if (!playing) {
                        var started = false
                        if (model.video_id && model.video_id !== "NULL") {
                            QmlRoomClient.consumeVideo(model.video_id)
                            started = true
                        }
                        if (model.audio_id && model.audio_id !== "NULL") {
                            QmlRoomClient.consumeAudio(model.audio_id)
                            started = true
                        }
                        if (started) {
                            playing = true
                        }
                    } else {
                        if (delegateItem.isFullView) {
                            eventLinter.focusDelegate(null)
                        }

                        if (model.video_id && model.video_id !== "NULL") {
                            if (mediaView.videoSource) {
                                mediaView.videoSource.flushAndClear()
                                mediaView.videoSource.safeDestroy()
                                mediaView.videoSource = null
                            }
                            QmlRoomClient.closeConsumer(model.video_id)
                            delete trackPtrMap[model.video_id]

                            // ✅ 전체보기 중이면 함께 종료
                            if (delegateItem.isFullView) {
                                eventLinter.fullRenderer.detachTrack()
                                eventLinter.focusDelegate(null)
                            }
                        }
                        if (model.audio_id && model.audio_id !== "NULL") {
                            if (mediaView.audioRenderer) {
                                mediaView.audioRenderer.destroy()
                                mediaView.audioRenderer = null
                            }
                            QmlRoomClient.closeConsumer(model.audio_id)
                        }
                        playing = false
                    }

                    // 전체 보기 버튼 텍스트 갱신
                    if (delegateItem.isFullView)
                        fullPlayButton.text = playing ? "Stop" : "Play"
                }
            }
            Button {
                id: deleteButton
                text: "삭제"
                anchors.top: parent.top
                anchors.right: parent.right
                visible: model.isLocal === true
                onClicked: {
                    if(consumeButton.playing) consumeButton.clicked()
                    const gid = model.groupId
                    console.log("Stop publishing group:", gid)
                    if (groupModel) groupModel.removeById(gid)
                    QmlRoomClient.stopGroupPublishing(gid)
                    
                    console.log("GroupView.qml: [DELETE] stopGroupPublishing called. Waiting for onGroupDeleted signal.");
                }
            }
        }
    }
}