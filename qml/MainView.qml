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

        // Media Views Area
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
                producerId: model.producerId
            }
        }

        // Chat View
        ChatView {
            Layout.preferredWidth: 400
            Layout.fillHeight: true
        }
    }

    Connections {
        target: RoomClient
        function onGroupsUpdated(groups) {
            mediaModel.clear();
            for (var i = 0; i < groups.length; ++i) {
                var group = groups[i];
                var producers = group.producers;
                for (var j = 0; j < producers.length; ++j) {
                    var producer = producers[j];
                    if (producer.kind === "video") {
                        mediaModel.append({
                            "groupId": group.id,
                            "userId": producer.userId,
                            "producerId": producer.id
                        });
                    }
                }
            }
        }
    }

    Component.onCompleted: {
        RoomClient.refreshGroups();
    }
}
