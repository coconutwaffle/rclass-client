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

    // === 전용 렌더러 ===
    VideoTrackRenderer {
        id: fullRenderer
    }
    // === 이벤트 라우터 ===
    QtObject {
        id: eventLinter
        property var fullRenderer: fullRenderer
        property var focusedDelegate: null   // 현재 확대된 delegate 참조

        function focusDelegate(delegateItem) {
            var found = false
            for (var i = 0; i < gridContainer.gridView.count; i++) {
                var item = gridContainer.gridView.itemAtIndex(i)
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
    FullView {
        id: fullContainer
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom // ✅ 기준점을 gridContainer가 아닌 parent(부모)의 바닥으로 변경
        }
        height: parent.height * 0.75 // ✅ 높이를 부모의 75%로 고정
    }
    // === 상단 Grid ===
    GroupGrid {
        id: gridContainer
        anchors {
            top: parent.top // ✅ 항상 상단에 고정
            left: parent.left 
            right: parent.right
        }
        height: hasFullView ? parent.height * 0.25 : parent.height // ✅ 높이 계산은 그대로 유지
    }

    // === 화면 공유 패널 (별도 컴포넌트) ===
    ScreenSharePanel {
        id: screenSharePanel
        anchors.fill: parent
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
                console.log("i: ", i)
                var currentItem = groupModel.get(i)
                var delegateItem = gridContainer.gridView.itemAtIndex(i)
                if (!delegateItem) continue

                if (currentItem.video_id === producerId) {
                    if (delegateItem.mediaViewRef.videoSource) {
                        delegateItem.mediaViewRef.visible = false; // 렌더링 큐를 비우도록 힌트
                        delegateItem.mediaViewRef.videoSource.detachTrack()
                        delegateItem.mediaViewRef.videoSource.flushAndClear()
                        delegateItem.mediaViewRef.videoSource.safeDestroy()
                        delegateItem.mediaViewRef.videoSource = null
                    }
                    var renderer = rendererComponent.createObject(delegateItem)
                    renderer.attachTrackFromPointer(trackPtr)
                    delegateItem.mediaViewRef.videoSource = renderer
                    
                    if (delegateItem.playButton.playing !== true)
                        delegateItem.playButton.playing = true
                    if (delegateItem.isFullView){
                        eventLinter.fullRenderer.attachTrackFromPointer(trackPtr)
                    }
                    break
                }

                if (currentItem.audio_id === producerId) {
                    if (delegateItem.mediaViewRef.audioRenderer) {
                        delegateItem.mediaViewRef.audioRenderer.detachTrack()
                        delegateItem.mediaViewRef.audioRenderer.destroy()
                        delegateItem.mediaViewRef.audioRenderer = null
                    }
                    var aRenderer = audioRendererComponent.createObject(delegateItem)
                    aRenderer.attachTrackFromPointer(trackPtr)
                    delegateItem.mediaViewRef.audioRenderer = aRenderer
                    break
                }
            }
            console.log("GroupView.qml onConsumed end")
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

            var delegateItem = gridContainer.gridView.itemAtIndex(i)
            if (!delegateItem) return

            // 현재 재생 여부 스냅샷
            var wasVideoPlaying = !!delegateItem.mediaViewRef.videoSource || delegateItem.playButton.playing
            var wasAudioPlaying = !!delegateItem.mediaViewRef.audioRenderer || delegateItem.playButton.playing

            // 1) 비디오 변경 처리
            if (change.videoChanged) {
                // (1) old 닫기
                if (delegateItem.mediaViewRef.videoSource) {
                    delegateItem.mediaViewRef.videoSource.detachTrack()
                    delegateItem.mediaViewRef.videoSource.flushAndClear()
                    delegateItem.mediaViewRef.videoSource.safeDestroy()
                    delegateItem.mediaViewRef.videoSource = null
                }

                if (change.oldVideoId && change.oldVideoId !== "NULL")
                    QmlRoomClient.closeConsumer(change.oldVideoId)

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
                if (delegateItem.mediaViewRef.audioRenderer) {
                    delegateItem.mediaViewRef.audioRenderer.destroy()
                    delegateItem.mediaViewRef.audioRenderer = null
                }

                if (change.oldAudioId && change.oldAudioId !== "NULL")
                    QmlRoomClient.closeConsumer(change.oldAudioId)

                if (wasAudioPlaying && change.newAudioId && change.newAudioId !== "NULL") {
                    QmlRoomClient.consumeAudio(change.newAudioId)
                    delegateItem.playButton.playing = true
                } else {
                    // 비디오와 묶여있다면 여기서 별도 off로 만들지 말고,
                    // 비디오 쪽 로직과 충돌 없게 조건적으로만 변경
                }
            }
            break
        }
    }

}
