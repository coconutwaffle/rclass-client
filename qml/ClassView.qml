// ClassView.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Coconut

Item {
    id: root
    signal backToLogin()
    Component.onCompleted: {
        console.log("ClassView loaded, requesting class list…")
        QmlRoomClient.clearError()
        QmlRoomClient.listClasses()
    }
    RowLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 10

        // 왼쪽: Class 리스트
        ColumnLayout {
            Layout.fillHeight: true
            Layout.preferredWidth: 300
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                Button {
                    text: "← Login"
                    onClicked: root.backToLogin()
                }
                TextField {
                    id: newClassName
                    placeholderText: "클래스 이름"
                    Layout.fillWidth: true
                    selectByMouse: true
                }
                Button {
                    text: "새 클래스"
                    enabled: newClassName.text.length > 0
                    onClicked: {
                        QmlRoomClient.clearError()
                        QmlRoomClient.createClass(newClassName.text)
                        newClassName.text = ""   // 입력창 초기화
                    }
                }
            }

            ListView {
                id: classList
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: QmlRoomClient.classModel
                clip: true

                delegate: Rectangle {
                    width: parent.width
                    height: 40
                    border.width: 1
                    border.color: ListView.isCurrentItem ? "blue" : "#ccc"
                    color: ListView.isCurrentItem ? "#e0f0ff" : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        Text { text: class_name; Layout.fillWidth: true }
                        Button {
                            text: "삭제"
                            onClicked: {
                                QmlRoomClient.clearError()
                                console.log("Deleting class:", class_id)
                                QmlRoomClient.deleteClass(class_id)
                            }
                        }
                    }

                    TapHandler {
                        acceptedButtons: Qt.LeftButton
                        onTapped: {
                            classList.currentIndex = index
                            QmlRoomClient.clearError()
                            console.log("Selected class:", class_id)
                            QmlRoomClient.listClassTime(class_id)
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: QmlRoomClient.lastError
                color: "red"
                wrapMode: Text.WordWrap
                visible: text.length > 0
            }
        }

        // 오른쪽: 선택된 Class의 ClassTime
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: classList.currentIndex >= 0
                          ? "ClassTime of " + QmlRoomClient.classModel.get(classList.currentIndex).id
                          : "ClassTime (Select a Class)"
                    font.bold: true
                }
                Button {
                    text: "시간 추가"
                    enabled: classList.currentIndex >= 0
                    onClicked: {
                        const c = QmlRoomClient.classModel.get(classList.currentIndex)
                        QmlRoomClient.clearError()
                        QmlRoomClient.addClassTime(
                            c.id,
                            "Mon", "09:00", "Mon", "10:00", "Asia/Seoul", 10
                        )
                    }
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: QmlRoomClient.classTimeModel
                clip: true

                delegate: Rectangle {
                    width: parent.width
                    height: 40
                    border.width: 1
                    border.color: "#ccc"

                    RowLayout {
                        anchors.fill: parent
                        Text {
                            text: "ID: " + model.lessonTimeId
                            Layout.fillWidth: true
                        }
                        Text {
                            text: model.startWeekday + " " + model.startTime
                                  + " ~ " + model.endWeekday + " " + model.endTime
                        }
                        Button {
                            text: "삭제"
                            onClicked: {
                                QmlRoomClient.clearError()
                                QmlRoomClient.deleteClassTime(model.lessonTimeId)
                            }
                        }
                    }
                }
            }
        }
    }
}
