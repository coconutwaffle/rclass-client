import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import Coconut 1.0

Rectangle {
    property int preferredWidth: 400
    property int preferredHeight: 300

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
        }

        TextField {
            id: userIdField
            placeholderText: "User ID"
            Layout.fillWidth: true
        }

        Button {
            text: "Join"
            Layout.fillWidth: true
            onClicked: {
                if (roomIdField.text && userIdField.text) {
                    RoomClient.join(roomIdField.text, userIdField.text)
                }
            }
        }
    }
}
