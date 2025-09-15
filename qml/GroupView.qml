import QtQuick
import QtQuick.Controls
import Coconut

GridView {
    id: root
    property var groupModel: null

    cellWidth: 210
    cellHeight: 190
    model: groupModel

    readonly property bool compact: height < cellHeight * 2
    flow: compact ? GridView.TopToBottom : GridView.LeftToRight
    flickableDirection: compact ? Flickable.HorizontalFlick : Flickable.VerticalFlick

    Component {
        id: rendererComponent
        VideoTrackRenderer {}
    }

    delegate: Item {
        width: 200
        height: 180

        MediaView {
            id: mediaView
            anchors.fill: parent
            groupId: model.groupId
            userId:  model.clientId
            videoId: model.video_id
            audioId: model.audio_id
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
                        if(mediaView.videoSource) {
                            mediaView.videoSource.destroy()
                            mediaView.videoSource = null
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
            }
        }
    }

    Component.onCompleted: {
        QmlRoomClient.refreshGroups();
    }

    Connections {
        target: QmlRoomClient

        function onConsumed(producerId, trackPtr) {
            if (trackPtr === 0) return; // Null pointer check

            for (var i = 0; i < groupModel.count; i++) {
                var currentItem = groupModel.get(i);
                var delegateItem = root.itemAtIndex(i);
                if (!delegateItem) continue;

                if (currentItem.video_id === producerId) {
                    var renderer = rendererComponent.createObject(delegateItem);
                    renderer.attachTrackFromPointer(trackPtr);
                    delegateItem.children[0].videoSource = renderer; // children[0] is the MediaView
                    return;
                }

                if (currentItem.audio_id === producerId) {
                    var aRenderer = Qt.createQmlObject('import Coconut 1.0; AudioTrackRenderer {}', delegateItem);
                    aRenderer.attachTrackFromPointer(trackPtr);
                    delegateItem.children[0].audioRenderer = aRenderer;
                    return;
                }
            }
        }

        function onGroupsReset(groups) {
            if (groupModel) groupModel.resetGroups(groups);
        }
        function onGroupCreated(groupdata) {
            if (groupModel) groupModel.upsert(groupdata);
        }
        function onGroupEdited(groupdata) {
            if (groupModel) groupModel.upsert(groupdata);
        }
        function onGroupDeleted(gid) {
            if (groupModel) groupModel.removeById(gid);
        }
    }
}
