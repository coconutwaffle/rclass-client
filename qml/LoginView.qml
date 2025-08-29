import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import Coconut 1.0

Rectangle {
    property int preferredWidth: 400
    property int preferredHeight: 300
    property bool joining: false
    property string errorMessage: ""

    width: preferredWidth
    height: preferredHeight
    color: "#f0f0f0"

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 10

        TextField {
            id: roomIdField
            placeholderText: "Room ID"
            Layout.fillWidth: true
            text: "default-room" // For faster testing
        }

        TextField {
            id: userIdField
            placeholderText: "User ID"
            Layout.fillWidth: true
            text: "qml-user" // For faster testing
        }

        Button {
            id: joinButton
            text: joining ? "Joining..." : "Join"
            enabled: !joining
            Layout.fillWidth: true
            onClicked: {
                if (roomIdField.text && userIdField.text) {
                    errorMessage = "" // Clear previous error
                    joining = true
                    RoomClient.join(roomIdField.text, userIdField.text)
                }
            }
        }

        Text {
            id: errorText
            text: errorMessage
            color: "red"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }

    Connections {
        target: RoomClient
        function onErrorOccurred(message) {
            // This signal can be emitted for various reasons.
            // We assume that if we are in the "joining" state, this error is related to the join attempt.
            if (joining) {
                errorMessage = message
                joining = false
            }
        }
    }
}