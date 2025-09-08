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
            
            readonly property bool compact: height < cellHeight * 2
            flow: compact ? GridView.TopToBottom : GridView.LeftToRight
            flickableDirection: compact ? Flickable.HorizontalFlick : Flickable.VerticalFlick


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
                            // 소비 시작
                            if (model.video_id && model.video_id !== "NULL")
                            {
                                QmlRoomClient.consumeVideo(model.video_id)
                                playing = true
                            }
                            if (model.audio_id && model.audio_id !== "NULL")
                            {
                                QmlRoomClient.consumeAudio(model.audio_id)
                                playing = true
                            }
                        } else {
                            // 소비 중단
                            if (model.video_id && model.video_id !== "NULL")
                            {
                                QmlRoomClient.closeConsumer(model.video_id)
                                if(mediaView.videoSource)
                                {
                                    console.log("try to destroy videoSource")
                                    try { 
                                        mediaView.videoSource.destroy() 
                                        console.log("vedioSource destroyed")
                                    } 
                                    catch(e) {
                                        console.log("destroy videoSource: "+ e)
                                    }
                                    mediaView.videoSource = null
                                } else
                                {
                                    console.log("videoSource not found")

                                }
                                

                            }
                            if (model.audio_id && model.audio_id !== "NULL")
                            {
                                console.log("try to destroy audioSource")
                                QmlRoomClient.closeConsumer(model.audio_id)
                                if (mediaView.audioRenderer) {
                                    try { 
                                        mediaView.audioRenderer.destroy() 
                                        console.log("audioSource destroyed")
                                    } 
                                    catch(e) {
                                        console.log("destroy audioSource: "+ e)
                                    }
                                    mediaView.audioRenderer = null
                                } else
                                {
                                    console.log("audioSource not found")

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
                    var flag = false;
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
                            flag = true;
                        }

                        if (groupModel.get(i).audio_id === producerId) {
                            var delegateItem2 = groupviwer.itemAtIndex(i);
                            var aRenderer = Qt.createQmlObject('import Coconut 1.0; AudioTrackRenderer {}', delegateItem2);
                            aRenderer.attachTrackFromPointer(trackPtr);
                            delegateItem2.children[0].audioRenderer = aRenderer;

                            // UI에 연결할 건 없음, 자동으로 소리 출력됨
                            console.log("Audio track attached for", groupModel.get(i).audio_id);
                            flag = false;
                        }

                        if(flag) return;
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

            LessonControls {
                Layout.fillWidth: true
                client: QmlRoomClient
            }

            ChatView {
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
}