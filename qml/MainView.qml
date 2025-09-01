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

        GroupListModel { id: groupModel } 
        GridView {
            id: groupviwer
            SplitView.fillWidth: true
            SplitView.fillHeight: true
            
            cellWidth: 210
            cellHeight: 190

            model: groupModel

            delegate: Item {
                width: 200
                height: 180

                MediaView {
                    anchors.fill: parent
                    groupId: model.groupId
                    userId:  model.clientId
                    videoId: model.video_id
                    audioId: model.audio_id
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {                        
                    if (model.video_id && model.video_id !== "NULL")
                        QmlRoomClient.consumeVideo(model.video_id);
                    if (model.audio_id && model.audio_id !== "NULL")
                        QmlRoomClient.consumeAudio(model.audio_id);
                    }
                }
            }
            Component.onCompleted: {
                QmlRoomClient.refreshGroups();
            }
            Connections {
                target: QmlRoomClient

                function onConsumed(producerId, trackPtr) {
                    console.log("onConsumed " + producerId);
                    if (trackPtr === 0) return; // Null pointer check
                    console.log("onConsumed trackptr not void");
                    console.log("groupModel.count = " + groupModel.count);
                    for (var i = 0; i < groupModel.count; i++) {
                        console.log("i = ", i);
                        if (groupModel.get(i).video_id === producerId) {
                            console.log("onConsumed groupModel.get(i).videoId === producerId found");
                            var delegateItem = groupviwer.itemAtIndex(i);
                            if (delegateItem) {
                                console.log("onConsumed delegateItem found");
                                var renderer = rendererComponent.createObject(delegateItem);
                                renderer.attachTrackFromPointer(trackPtr);
                                delegateItem.children[0].videoSource = renderer; // children[0] is the MediaView
                            }
                            return;
                        }

                        if (groupModel.get(i).audio_id === producerId) {
                            // 그냥 QML에 직접 AudioTrackRenderer 생성
                            var aRenderer = Qt.createQmlObject('import Coconut 1.0; AudioTrackRenderer {}', item);
                            aRenderer.attachTrackFromPointer(trackPtr);
                            item.children[0].audioRenderer = aRenderer;

                            // UI에 연결할 건 없음, 자동으로 소리 출력됨
                            console.log("Audio track attached for", groupModel.get(i).userId);
                            return;
                        }
                    }
                }

                function onGroupsReset(groups)
                {
                    groupModel.resetGroups(groups)
                }
                function onGroupCreated(gropudata) {
                    groupModel.upsert(gropudata);
                }
                function onGroupEdited(gropudata) {
                    groupModel.upsert(gropudata);
                }

                function onGroupDeleted(gid) {
                    groupModel.removeById(gid);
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
}