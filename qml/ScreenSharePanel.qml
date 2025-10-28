import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Item{
    // === 화면 공유 패널 (플로팅 UI) ===
    Frame {
        id: sharePanel
        width: 450
        anchors {
            bottom: floatingShareButton.top
            horizontalCenter: parent.horizontalCenter
            bottomMargin: 15
        }
        padding: 0
        visible: false
        z: 99

        ColumnLayout {
            width: parent.width
            spacing: 12

            // --- 헤더 ---
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 12
                Label {
                    text: "화면 공유 설정"
                    color: "white"
                    font.bold: true
                    font.pointSize: 12
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: "✕"
                    font.bold: true
                    onClicked: sharePanel.visible = false
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: "#34495e" }

            // --- 설정 섹션 ---
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 12
                spacing: 8

                Label { text: "공유 유형"; color: "white" }
                ComboBox {
                    id: shareTypeCombo
                    Layout.fillWidth: true
                    model: [
                        { name: "모니터", type: 2 },
                        { name: "윈도우", type: 1 }
                    ]
                    textRole: "name"
                }

                Label { text: "공유 대상"; color: "white" }
                ComboBox {
                    id: targetCombo
                    Layout.fillWidth: true
                    model: [
                        { name: "(선택 안 함)", index: -1 }
                    ].concat(
                        shareTypeCombo.currentIndex === 0
                            ? QmlRoomClient.monitorlist
                            : QmlRoomClient.windowlist
                    )
                    textRole: "name"
                }

                                Label { text: "오디오 장치"; color: "white"; visible: false }
                                ComboBox {
                                    id: audioCombo
                                    Layout.fillWidth: true
                                    model: [{ name: "(선택 안 함)", index: -1 }].concat(QmlRoomClient.audioDevices)
                                    textRole: "name"
                                    visible: false
                                }    
                Item { Layout.preferredHeight: 10 }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        text: "디바이스 새로고침"
                        onClicked: QmlRoomClient.refreshDevices()
                        Layout.fillWidth: true
                    }
                    Button {
                        id: startShareButton
                        text: "공유 시작"
                        Layout.fillWidth: true
                        highlighted: true
                        onClicked: {
                            const type = shareTypeCombo.model[shareTypeCombo.currentIndex].type
                            const videoIndex =
                                targetCombo.currentIndex > 0
                                    ? targetCombo.model[targetCombo.currentIndex].index ?? (targetCombo.currentIndex - 1)
                                    : -1
                            const audioIndex =
                                audioCombo.currentIndex > 0
                                    ? audioCombo.model[audioCombo.currentIndex].index ?? (audioCombo.currentIndex - 1)
                                    : -1

                            console.log("startGroupPublishing", videoIndex, type, audioIndex)
                            QmlRoomClient.startGroupPublishing(videoIndex, type, audioIndex)
                            sharePanel.visible = false // 공유 시작 후 패널 닫기
                        }
                    }
                }
            }
        }
    }

    // === 화면 공유 플로팅 버튼 ===
    Button {
        id: floatingShareButton
        text: "화면 공유"
        anchors {
            bottom: parent.bottom
            horizontalCenter: parent.horizontalCenter
            bottomMargin: 20
        }
        z: 100
        // ✅ 패널이 보이거나, 마우스가 근처에 있을 때만 버튼 보이기
        opacity: sharePanel.visible || buttonHoverArea.containsMouse ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: 300 } }

        onClicked: {
            sharePanel.visible = !sharePanel.visible
        }
    }

    // === 버튼 근처 마우스 감지 영역 ===

    MouseArea {
        id: buttonHoverArea
        
        // 버튼보다 약간 더 큰 투명한 영역을 가짐
        anchors.centerIn: floatingShareButton
        width: floatingShareButton.width + 20
        height: floatingShareButton.height + 20
        hoverEnabled: true

        z: 101 // ✅ 버튼(z:100)보다 위에 있도록 설정하여 마우스 이벤트를 가로채지 않도록 함



        // ✅ 마우스 클릭 이벤트를 아래에 있는 버튼으로 전달
        onClicked: floatingShareButton.clicked()
        // --- 디버그용 윤곽선 ---
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.color: "red"
            border.width: 1
        }
    }
}