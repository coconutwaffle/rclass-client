// GroupView.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import Coconut

Item {
    id: groupRoot
    anchors.fill: parent

    property var groupModel: null
    property var trackPtrMap: ({})
    property bool hasFullView: false

    Component { id: rendererComponent; VideoTrackRenderer {} }

    // === 이벤트 라우터 ===
    QtObject {
        id: eventLinter
        property var fullRenderer: fullRenderer
        property var focusedDelegate: null   // 현재 확대된 delegate 참조

        function focusDelegate(delegateItem) {
            for (var i = 0; i < grid.count; i++) {
                var item = grid.itemAtIndex(i)
                if (!item) continue
                item.isFullView = (item === delegateItem)
            }
            groupRoot.hasFullView = (delegateItem !== null)
            focusedDelegate = delegateItem
        }

        function togglePlay() {
            if (focusedDelegate && focusedDelegate.togglePlay)
                focusedDelegate.togglePlay()
        }
    }

    // === 상단 Grid ===
    Rectangle {
        id: gridContainer
        anchors { 
            top: parent.top 
            left: parent.left 
            right: parent.right
        }
        height: hasFullView ? parent.height * 0.25 : parent.height
        color: "#202020"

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

            delegate: Item {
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
                            enlargedVideo.visible = true
                        }
                    } else {
                        eventLinter.fullRenderer.detachTrack()
                        enlargedVideo.visible = false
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
                            if (model.video_id && model.video_id !== "NULL") {
                                QmlRoomClient.consumeVideo(model.video_id)
                                playing = true
                            }
                            if (model.audio_id && model.audio_id !== "NULL") {
                                QmlRoomClient.consumeAudio(model.audio_id)
                                playing = true
                            }
                        } else {
                            if (model.video_id && model.video_id !== "NULL") {
                                QmlRoomClient.closeConsumer(model.video_id)
                                if (mediaView.videoSource) {
                                    mediaView.videoSource.destroy()
                                    mediaView.videoSource = null
                                }
                                delete trackPtrMap[model.video_id]

                                // ✅ 전체보기 중이면 함께 종료
                                if (delegateItem.isFullView) {
                                    eventLinter.fullRenderer.detachTrack()
                                    enlargedVideo.visible = false
                                    eventLinter.focusDelegate(null)
                                }
                            }
                            if (model.audio_id && model.audio_id !== "NULL") {
                                QmlRoomClient.closeConsumer(model.audio_id)
                                if (mediaView.audioRenderer) {
                                    mediaView.audioRenderer.destroy()
                                    mediaView.audioRenderer = null
                                }
                            }
                            playing = false
                        }

                        // 전체 보기 버튼 텍스트 갱신
                        if (delegateItem.isFullView)
                            fullPlayButton.text = playing ? "Stop" : "Play"
                    }
                }
            }
        }
    }

    // === 하단 전체화면 ===
    Rectangle {
        id: fullContainer
        anchors {
            top: gridContainer.bottom
            left: parent.left
            right: parent.right
            bottom: sharePanel.top
        }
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

    // === 전용 렌더러 ===
    VideoTrackRenderer {
        id: fullRenderer
    }

    // === C++ ↔ QML 연결 ===
    Component.onCompleted: QmlRoomClient.refreshGroups()

    Connections {
        target: QmlRoomClient

        function onConsumed(producerId, trackPtr) {
            if (trackPtr === 0) return
            trackPtrMap[producerId] = trackPtr

            for (var i = 0; i < groupModel.count; i++) {
                var currentItem = groupModel.get(i)
                var delegateItem = grid.itemAtIndex(i)
                if (!delegateItem) continue

                if (currentItem.video_id === producerId) {
                    var renderer = rendererComponent.createObject(delegateItem)
                    renderer.attachTrackFromPointer(trackPtr)
                    delegateItem.mediaViewRef.videoSource = renderer
                    
                    if (delegateItem.playButton.playing !== true)
                        delegateItem.playButton.playing = true
                    if (delegateItem.isFullView){
                        eventLinter.fullRenderer.attachTrackFromPointer(trackPtr)
                        enlargedVideo.visible = true
                    }
                    break
                }

                if (currentItem.audio_id === producerId) {
                    var aRenderer = Qt.createQmlObject('import Coconut 1.0; AudioTrackRenderer {}', delegateItem)
                    aRenderer.attachTrackFromPointer(trackPtr)
                    delegateItem.children[0].audioRenderer = aRenderer
                    break
                }
            }
        }

        function onGroupsReset(groups) {
            if (groupModel) groupModel.resetGroups(groups)
            eventLinter.focusDelegate(null)
        }
        function onGroupCreated(groupdata) {
            if (groupModel) groupModel.upsert(groupdata)
        }
        function onGroupEdited(groupdata) {
            if (groupModel) groupModel.upsert(groupdata)
        }
        function onGroupDeleted(gid) {
            if (groupModel) groupModel.removeById(gid)
            eventLinter.focusDelegate(null)
        }
    }
}
