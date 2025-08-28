import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import Coconut 1.0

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
                color: model.userId === RoomClient.userId ? "#e0f0ff" : "#f0f0f0"
                radius: 5
                
                Column {
                    id: content
                    spacing: 2
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 5

                    Text {
                        text: model.userId
                        font.bold: true
                        color: "#333"
                    }
                    Text {
                        text: model.message
                        wrapMode: Text.WordWrap
                        color: "#555"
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
        target: RoomClient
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
            RoomClient.chatSend(messageInput.text, "ALL", []);
            messageInput.clear();
        }
    }
}
