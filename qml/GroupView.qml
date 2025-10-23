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
    Component { id: audioRendererComponent; AudioTrackRenderer {} }

    // === 이벤트 라우터 ===
    QtObject {
        id: eventLinter
        property var fullRenderer: fullRenderer
        property var focusedDelegate: null   // 현재 확대된 delegate 참조

        function focusDelegate(delegateItem) {
            var found = false
            for (var i = 0; i < grid.count; i++) {
                var item = grid.itemAtIndex(i)
                if (!item) continue
                if(found) item.isFullView = false
                else {
                    found = (item === delegateItem)
                    item.isFullView = found
                }
            }

            if(found)
            {
                groupRoot.hasFullView = true
                focusedDelegate = delegateItem
            } else {
                groupRoot.hasFullView = false
                focusedDelegate = null
            }
        }

        function togglePlay() {
            if (focusedDelegate && focusedDelegate.togglePlay)
                focusedDelegate.togglePlay()
        }
    }

    // === 하단 전체화면 ===
    Rectangle {
        id: fullContainer
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom // ✅ 기준점을 gridContainer가 아닌 parent(부모)의 바닥으로 변경
        }
        height: parent.height * 0.75 // ✅ 높이를 부모의 75%로 고정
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

    // === 상단 Grid ===
    Rectangle {
        id: gridContainer
        anchors { 
            top: parent.top // ✅ 항상 상단에 고정
            left: parent.left 
            right: parent.right
        }
        height: hasFullView ? parent.height * 0.25 : parent.height // ✅ 높이 계산은 그대로 유지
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
                            enlargedVideo.visible = true
                        } else {
                            enlargedVideo.visible = false
                        }
                    } else {
                        if (eventLinter.fullRenderer) {
                            eventLinter.fullRenderer.detachTrack()
                        }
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
                Button {
                    id: deleteButton
                    text: "삭제"
                    anchors.top: parent.top
                    anchors.right: parent.right
                    visible: model.isLocal === true   // 🔸 isLocal인 경우만 노출
                    background: Rectangle {
                        color: "red"
                        radius: 4
                    }
                    onClicked: {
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

        // === 화면 공유 패널 (플로팅 UI) ===
        Frame {
            id: sharePanel
            width: 450
            anchors {
                bottom: floatingShareButton.top
                horizontalCenter: parent.horizontalCenter
                bottomMargin: 15
            }
            padding: 0
            visible: false
            z: 99
    
            background: Rectangle {
                color: "#2c3e50"
                radius: 12
                border.color: "#34495e"
                border.width: 1
            }
    
            ColumnLayout {
                width: parent.width
                spacing: 12
    
                // --- 헤더 ---
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 12
                    Label {
                        text: "화면 공유 설정"
                        color: "white"
                        font.bold: true
                        font.pointSize: 12
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: "✕"
                        font.bold: true
                        onClicked: sharePanel.visible = false
                        background: Rectangle { color: "transparent" }
                        contentItem: Text {
                            text: parent.text
                            color: "#bdc3c7"
                            font: parent.font
                        }
                    }
                }
    
                Rectangle { Layout.fillWidth: true; height: 1; color: "#34495e" }
    
                // --- 설정 섹션 ---
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 12
                    spacing: 8
    
                    Label { text: "공유 유형"; color: "white" }
                    ComboBox {
                        id: shareTypeCombo
                        Layout.fillWidth: true
                        model: [
                            { name: "모니터", type: 2 },
                            { name: "윈도우", type: 1 }
                        ]
                        textRole: "name"
                    }
    
                    Label { text: "공유 대상"; color: "white" }
                    ComboBox {
                        id: targetCombo
                        Layout.fillWidth: true
                        model: [
                            { name: "(선택 안 함)", index: -1 }
                        ].concat(
                            shareTypeCombo.currentIndex === 0
                                ? QmlRoomClient.monitorlist
                                : QmlRoomClient.windowlist
                        )
                        textRole: "name"
                    }
    
                                    Label { text: "오디오 장치"; color: "white"; visible: false }
                                    ComboBox {
                                        id: audioCombo
                                        Layout.fillWidth: true
                                        model: [{ name: "(선택 안 함)", index: -1 }].concat(QmlRoomClient.audioDevices)
                                        textRole: "name"
                                        visible: false
                                    }    
                    Item { Layout.preferredHeight: 10 }
    
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            text: "디바이스 새로고침"
                            onClicked: QmlRoomClient.refreshDevices()
                            Layout.fillWidth: true
                        }
                        Button {
                            id: startShareButton
                            text: "공유 시작"
                            Layout.fillWidth: true
                            highlighted: true
                            onClicked: {
                                const type = shareTypeCombo.model[shareTypeCombo.currentIndex].type
                                const videoIndex =
                                    targetCombo.currentIndex > 0
                                        ? targetCombo.model[targetCombo.currentIndex].index ?? (targetCombo.currentIndex - 1)
                                        : -1
                                const audioIndex =
                                    audioCombo.currentIndex > 0
                                        ? audioCombo.model[audioCombo.currentIndex].index ?? (audioCombo.currentIndex - 1)
                                        : -1
    
                                console.log("startGroupPublishing", videoIndex, type, audioIndex)
                                QmlRoomClient.startGroupPublishing(videoIndex, type, audioIndex)
                                sharePanel.visible = false // 공유 시작 후 패널 닫기
                            }
                        }
                    }
                }
            }
        }
    
                    // === 화면 공유 플로팅 버튼 ===
                    Button {
                        id: floatingShareButton
                        text: "화면 공유"
                        anchors {
                            bottom: parent.bottom
                            horizontalCenter: parent.horizontalCenter
                            bottomMargin: 20
                        }
                        z: 100
                        // ✅ 패널이 보이거나, 마우스가 근처에 있을 때만 버튼 보이기
                        opacity: sharePanel.visible || buttonHoverArea.containsMouse ? 1.0 : 0.0
                        Behavior on opacity { NumberAnimation { duration: 300 } }
                
                        onClicked: {
                            sharePanel.visible = !sharePanel.visible
                        }
                
                        background: Rectangle {
                            color: sharePanel.visible ? "#c0392b" : "#2980b9"
                            radius: 22
                            border.color: Qt.lighter(color, 1.2)
                            border.width: 1
                            Behavior on color { ColorAnimation { duration: 200 } }
                        }
                        contentItem: Text {
                            text: parent.text
                            color: "white"
                            font.bold: true
                            font.pointSize: 11
                            padding: 12
                        }
                    }
                
                            // === 버튼 근처 마우스 감지 영역 ===
                
                            MouseArea {
                
                                id: buttonHoverArea
                
                                // 버튼보다 약간 더 큰 투명한 영역을 가짐
                
                                anchors.centerIn: floatingShareButton
                
                                width: floatingShareButton.width + 20
                
                                height: floatingShareButton.height + 20
                
                                hoverEnabled: true
                
                                z: 101 // ✅ 버튼(z:100)보다 위에 있도록 설정하여 마우스 이벤트를 가로채지 않도록 함
                
                        
                
                                // ✅ 마우스 클릭 이벤트를 아래에 있는 버튼으로 전달
                
                                onClicked: floatingShareButton.clicked()
                
                        
                
                                        // --- 디버그용 윤곽선 ---
                
                        
                
                                        Rectangle {
                
                        
                
                                            anchors.fill: parent
                
                        
                
                                            color: "transparent"
                
                        
                
                                            // border.color: "red"
                
                        
                
                                            // border.width: 1
                
                        
                
                                        }
                
                        
                
                                        // --- 디버그용 윤곽선 끝 ---
                
                            }    // === 전용 렌더러 ===
    VideoTrackRenderer {
        id: fullRenderer
    }

    // === C++ ↔ QML 연결 ===
    Component.onCompleted: QmlRoomClient.refreshGroups()

    Connections {
        target: QmlRoomClient

        function onConsumed(producerId, trackPtr) {
            if (trackPtr === 0) return
            console.log("onConsumed called", producerId)
            trackPtrMap[producerId] = trackPtr

            for (var i = 0; i < groupModel.count; i++) {
                var currentItem = groupModel.get(i)
                var delegateItem = grid.itemAtIndex(i)
                if (!delegateItem) continue

                if (currentItem.video_id === producerId) {
                    if (delegateItem.mediaViewRef.videoSource) {
                        delegateItem.mediaViewRef.videoSource.destroy()
                        delegateItem.mediaViewRef.videoSource = null
                    }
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
                    if (delegateItem.mediaViewRef.audioRenderer) {
                        delegateItem.mediaViewRef.audioRenderer.destroy()
                        delegateItem.mediaViewRef.audioRenderer = null
                    }
                    var aRenderer = audioRendererComponent.createObject(delegateItem)
                    aRenderer.attachTrackFromPointer(trackPtr)
                    delegateItem.mediaViewRef.audioRenderer = aRenderer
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
    Connections {
        target: groupModel

        function onVideoIdChanged(groupId, oldId, newId) {
            restartMedia(groupId, { videoChanged: true, oldVideoId: oldId, newVideoId: newId })
        }

        function onAudioIdChanged(groupId, oldId, newId) {
            restartMedia(groupId, { audioChanged: true, oldAudioId: oldId, newAudioId: newId })
        }
    }

    function restartMedia(groupId, change) {
        for (var i = 0; i < groupModel.count; ++i) {
            var data = groupModel.get(i)
            if (data.groupId !== groupId) continue

            var delegateItem = grid.itemAtIndex(i)
            if (!delegateItem) return

            // 현재 재생 여부 스냅샷
            var wasVideoPlaying = !!delegateItem.mediaViewRef.videoSource || delegateItem.playButton.playing
            var wasAudioPlaying = !!delegateItem.mediaViewRef.audioRenderer || delegateItem.playButton.playing

            // 1) 비디오 변경 처리
            if (change.videoChanged) {
                // (1) old 닫기
                if (change.oldVideoId && change.oldVideoId !== "NULL")
                    QmlRoomClient.closeConsumer(change.oldVideoId)

                if (delegateItem.mediaViewRef.videoSource) {
                    delegateItem.mediaViewRef.videoSource.destroy()
                    delegateItem.mediaViewRef.videoSource = null
                }

                // (2) 이전에 재생 중이었다면 새로 시작
                if (wasVideoPlaying && change.newVideoId && change.newVideoId !== "NULL") {
                    QmlRoomClient.consumeVideo(change.newVideoId)
                    // 버튼 상태 유지
                    delegateItem.playButton.playing = true
                } else {
                    // 이전에 안 보고 있었다면 굳이 시작하지 않음
                    delegateItem.playButton.playing = false
                }
            }

            // 2) 오디오 변경 처리
            if (change.audioChanged) {
                if (change.oldAudioId && change.oldAudioId !== "NULL")
                    QmlRoomClient.closeConsumer(change.oldAudioId)

                if (delegateItem.mediaViewRef.audioRenderer) {
                    delegateItem.mediaViewRef.audioRenderer.destroy()
                    delegateItem.mediaViewRef.audioRenderer = null
                }

                if (wasAudioPlaying && change.newAudioId && change.newAudioId !== "NULL") {
                    QmlRoomClient.consumeAudio(change.newAudioId)
                    delegateItem.playButton.playing = true
                } else {
                    // 비디오와 묶여있다면 여기서 별도 off로 만들지 말고,
                    // 비디오 쪽 로직과 충돌 없게 조건적으로만 변경
                }
            }

            // 전체보기 유지 처리 (onConsumed에서 자동 붙지만, UX 보정)
            if (delegateItem.isFullView) {
                // 새 트랙 attach는 onConsumed에서 처리되므로 여기선 표시만 보정
                enlargedVideo.visible = wasVideoPlaying // 이전에 보던 상태를 유지하는 느낌
            }
            break
        }
    }

}
