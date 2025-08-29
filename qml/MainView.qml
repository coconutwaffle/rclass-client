import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import Coconut 1.0

Rectangle {
    property int preferredWidth: 1280
    property int preferredHeight: 720

    width: preferredWidth
    height: preferredHeight
    color: "#e0e0e0"

    RowLayout {
        anchors.fill: parent
        spacing: 10

        GridView {
            id: mediaGrid
            Layout.fillWidth: true
            Layout.fillHeight: true
            cellWidth: 210
            cellHeight: 190
            model: ListModel { id: mediaModel }

            delegate: MediaView {
                width: 200
                height: 180
                groupId: model.groupId
                userId: model.userId
                videoId: model.videoId
                audioId: model.audioId
            }
        }

        ChatView {
            Layout.preferredWidth: 400
            Layout.fillHeight: true
        }
    }

    Connections {
        target: RoomClient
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
