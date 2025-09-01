import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Rectangle {
    id: root
    width: 400
    height: 600
    color: "#ffffff"

    ColumnLayout {
        anchors.fill: parent
        spacing: 5

        ListView {
            id: messageView
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: ListModel { id: chatModel }

            delegate: Rectangle {
                width: parent.width
                height: content.height + 10
                color: model.userId === QmlRoomClient.userId ? "#e0f0ff" : "#f0f0f0"
                radius: 5
                
                ColumnLayout {
                    id: content
                    width: parent.width

                    Text {
                        text: model.userId
                        font.bold: true
                        color: "#333"
                    }
                    Text {
                        text: model.message
                        wrapMode: Text.WordWrap
                        color: "#555"
                        Layout.fillWidth: true
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true

            TextField {
                id: messageInput
                placeholderText: "Enter message..."
                Layout.fillWidth: true
                onAccepted: sendMessage()
            }

            Button {
                text: "Send"
                onClicked: sendMessage()
            }
        }
    }

    Connections {
        target: QmlRoomClient
        function onChatReceived(message) {
            chatModel.append({
                "userId": message.from,
                "message": message.msg
            });
            messageView.positionViewAtEnd();
        }
    }

    function sendMessage() {
        if (messageInput.text) {
            QmlRoomClient.chatSend(messageInput.text, "ALL", []);
            messageInput.clear();
        }
    }
}
