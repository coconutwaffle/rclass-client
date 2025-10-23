//StudentAttendanceCard.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property bool editable: false
    Layout.fillWidth: true
    height: frame.height

    property var attendanceResult: ({})
    property string studentId: ""
    property var timelineModel: []

    signal editRequested(string studentId, string currentStatus, string currentReason, bool guest)

    readonly property var currentStudentResult: attendanceResult.results && attendanceResult.results[studentId]
                                                ? attendanceResult.results[studentId]
                                                : null
    readonly property real totalDuration: attendanceResult.lesson_end > attendanceResult.lesson_start
                                          ? (attendanceResult.lesson_end - attendanceResult.lesson_start)
                                          : 1

    onCurrentStudentResultChanged: {
        var newModel = []
        if (!currentStudentResult || !currentStudentResult.per_block) {
            timelineModel = []
            return
        }

        var blocks = currentStudentResult.per_block
        var lastEndTime = 0

        for (var i = 0; i < blocks.length; i++) {
            var block = blocks[i]
            if (block.start_ms > totalDuration) continue
            if (block.end_ms < block.start_ms) continue

            if (block.start_ms > lastEndTime) {
                newModel.push({ isGap: true, label: "NO_INFO", start_ms: lastEndTime, end_ms: block.start_ms })
            }

            newModel.push({ isGap: false, label: block.label, start_ms: block.start_ms, end_ms: block.end_ms })
            lastEndTime = block.end_ms
        }

        if (lastEndTime < totalDuration) {
            newModel.push({ isGap: true, label: "NO_INFO", start_ms: lastEndTime, end_ms: totalDuration })
        }

        timelineModel = newModel
        barCanvas.requestPaint()
    }

    function blockColor(label) {
        if (label === "NO_CAMERA") return "black"
        if (label === "NO_FACE") return "red"
        if (label === "OPEN" || label === "NOT_OPEN") return "blue"
        return "grey"
    }

    Frame {
        id: frame
        Layout.fillWidth: true
        padding: 10

        ColumnLayout {
            width: parent.width
            spacing: 10

        Label {
            Layout.fillWidth: true
            textFormat: Text.RichText
            text: "<b>학생 ID:</b> " + (currentStudentResult && currentStudentResult.name
                                    ? currentStudentResult.name
                                    : studentId)
            font.pixelSize: 16
            elide: Text.ElideRight         // 너무 길면 ...
            wrapMode: Text.NoWrap          // 줄바꿈 안함
            horizontalAlignment: Text.AlignLeft
            ToolTip.text: studentId        // hover 시 전체 표시
        }

            Canvas {
                id: barCanvas
                Layout.fillWidth: true
                height: 30

                onPaint: {
                    var ctx = getContext("2d")
                    ctx.save()
                    ctx.clearRect(0, 0, width, height)
                    ctx.fillStyle = "#eeeeee"
                    ctx.fillRect(0, 0, width, height)

                    if (!timelineModel) return

                    for (var i = 0; i < timelineModel.length; i++) {
                        var block = timelineModel[i]
                        if (block.isGap) continue
                        var x = (block.start_ms / totalDuration) * width
                        var w = ((block.end_ms - block.start_ms) / totalDuration) * width
                        ctx.fillStyle = blockColor(block.label)
                        ctx.fillRect(x, 0, w, height)
                    }

                    ctx.restore()
                }

                Repeater {
                    model: timelineModel
                    delegate: Item {
                        readonly property real blockStartTime: modelData.start_ms
                        readonly property real blockDuration: modelData.end_ms - modelData.start_ms
                        x: (blockStartTime / totalDuration) * barCanvas.width
                        width: (blockDuration / totalDuration) * barCanvas.width
                        height: parent.height

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: modelData.label + " (" + Math.round(blockDuration / 1000) + "s)"
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: "<b>상태:</b>"
                    font.pixelSize: 18
                }

                Label {
                    text: currentStudentResult ? currentStudentResult.status : "데이터 없음"
                    font.pixelSize: 18
                    color: {
                        if (!currentStudentResult) return "black"
                        switch (currentStudentResult.status) {
                            case "present": return "green"
                            case "late": return "orange"
                            case "early_exit": return "darkorange"
                            case "absent": return "red"
                            default: return "black"
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                // 🔹 수정 버튼만 추가
                Button {
                    visible: root.editable
                    text: "수정"
                    onClicked: {
                        console.log("수정 버튼" + studentId)
                        if (currentStudentResult) {
                            root.editRequested(
                                studentId,
                                currentStudentResult.status,
                                currentStudentResult.reason,
                                currentStudentResult.guest
                            )
                        }
                    }
                }
            }
        }
    }
}
