// ClassView.qml
import QtQuick
import QtQuick.Controls 6.2
import QtQuick.Layouts
import Coconut

Item {
    id: root
    property int preferredWidth: 1280
    property int preferredHeight: 720
    property string title: "수업 관리"

    // --- 수업 시간 추가 UI 로직 ---
    property var _timeSlots: {
        let slots = [];
        for (let h = 0; h < 24; h++) {
            slots.push(`${h.toString().padStart(2, '0')}:00`);
            slots.push(`${h.toString().padStart(2, '0')}:30`);
        }
        return slots;
    }

    function updateEndTime() {
        const startIndex = startTime.currentIndex;
        if (startIndex === -1 || startIndex >= _timeSlots.length - 1) {
            endTime.model = ["24:00"]
            endTime.currentIndex = 0
            return;
        };

        const newEndTimeModel = _timeSlots.slice(startIndex + 1);
        newEndTimeModel.push("24:00");
        endTime.model = newEndTimeModel;
        endTime.currentIndex = 0;
    }
    // --- 로직 끝 ---

    signal showRoomList(string classId, string className)

    Component.onCompleted: {
        console.log("ClassView loaded, requesting class list…")
        QmlRoomClient.clearError()
        QmlRoomClient.listClasses()
        root.updateEndTime()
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
                TextField {
                    id: newClassName
                    placeholderText: "수업 이름"
                    Layout.fillWidth: true
                    selectByMouse: true
                }
                Button {
                    text: "새 수업"
                    enabled: newClassName.text.length > 0
                    onClicked: {
                        QmlRoomClient.clearError()
                        QmlRoomClient.createClass(newClassName.text)
                        newClassName.text = ""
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
                            onClicked: QmlRoomClient.deleteClass(class_id)
                        }
                        Button {
                            text: "결과 보기"
                            onClicked: root.showRoomList(class_id, class_name)
                        }
                    }

                    TapHandler {
                        onTapped: {
                            classList.currentIndex = index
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

            Label {
                text: classList.currentIndex >= 0
                      ? QmlRoomClient.classModel.get(classList.currentIndex).class_name + "의 수업 시간"
                      : "수업 시간 (수업을 선택하세요)"
                font.bold: true
            }

            RowLayout {
                spacing: 8
                ComboBox { 
                    id: startDay
                    model: ["Mon","Tue","Wed","Thu","Fri","Sat","Sun"]
                    displayText: {
                        switch(currentText) {
                            case "Mon": return "월";
                            case "Tue": return "화";
                            case "Wed": return "수";
                            case "Thu": return "목";
                            case "Fri": return "금";
                            case "Sat": return "토";
                            case "Sun": return "일";
                            default: return "";
                        }
                    }
                }
                ComboBox {
                    id: startTime
                    model: root._timeSlots
                    currentIndex: 18 // Default to 09:00
                    onCurrentIndexChanged: root.updateEndTime()
                }
                Label { text: "~"; font.bold: true }
                ComboBox { id: endTime }
                Button {
                    text: "시간 추가"
                    enabled: classList.currentIndex >= 0 && startTime.currentIndex >= 0 && endTime.currentIndex >= 0
                    onClicked: {
                        const c = QmlRoomClient.classModel.get(classList.currentIndex)
                        // endDay is same as startDay
                        QmlRoomClient.addClassTime(c.class_id, startDay.currentText, startTime.currentText, startDay.currentText, endTime.currentText, "Asia/Seoul", 10)
                    }
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: QmlRoomClient.classTimeModel
                clip: true
                delegate: Rectangle {
                    width: parent.width; height: 40; border.width: 1; border.color: "#ccc"
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        Text {
                            text: start.weekday + " " + start.time + " ~ " + end.time
                            Layout.fillWidth: true
                        }
                        Button { text: "삭제"; onClicked: QmlRoomClient.deleteClassTime(lessonTimeId) }
                    }
                }
            }
        }
    }
}
