import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Rectangle {
    property int preferredWidth: 1280
    property int preferredHeight: 720

    width: preferredWidth
    height: preferredHeight
    color: "#e0e0e0"

    Component {
        id: rendererComponent
        VideoTrackRenderer {}
    }

    SplitView {
        orientation: Qt.Horizontal
        anchors.fill: parent

        GridView {
            id: mediaGrid
            // Use attached properties for SplitView
            SplitView.fillWidth: true
            SplitView.fillHeight: true
            
            cellWidth: 210
            cellHeight: 190
            model: ListModel { id: mediaModel }

            delegate: Item {
                width: 200
                height: 180

                MediaView {
                    anchors.fill: parent
                    groupId: model.groupId
                    userId: model.userId
                    videoId: model.videoId
                    audioId: model.audioId
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: RoomClient.consumeVideo(model.videoId)
                }
            }
        }

        ColumnLayout {
            // Use attached properties for SplitView
            SplitView.preferredWidth: 400
            SplitView.maximumWidth: 600
            SplitView.fillHeight: true

            PublishView {
                Layout.fillWidth: true
            }

            ChatView {
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }


    Connections {
        target: RoomClient

        function onConsumed(producerId, consumerId, trackPtr) {
            if (trackPtr === 0) return; // Null pointer check

            for (var i = 0; i < mediaModel.count; i++) {
                if (mediaModel.get(i).videoId === producerId) {
                    var delegateItem = mediaGrid.itemAtIndex(i);
                    if (delegateItem) {
                        var renderer = rendererComponent.createObject(delegateItem);
                        renderer.attachTrackFromPointer(trackPtr);
                        delegateItem.children[0].videoSource = renderer; // children[0] is the MediaView
                    }
                    return;
                }
            }
        }

        function onGroupsChanged() {
            mediaModel.clear();
            var groups = RoomClient.groups;
            for (var i = 0; i < groups.length; ++i) {
                var group = groups[i];
                if (group.video_id) { // Check if video_id exists and is not empty
                    mediaModel.append({
                        "groupId": group.groupId,
                        "userId": group.clientId,
                        "videoId": group.video_id,
                        "audioId": group.audio_id
                    });
                }
            }
        }
    }

    Component.onCompleted: {
        RoomClient.refreshGroups();
    }
}
