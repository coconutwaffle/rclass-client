import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Represents the attendance visualization for a single student
Item {
    id: root
    property bool editable: false
    Layout.fillWidth: true // Take up the width assigned by the ColumnLayout
    height: frame.height   // Set height explicitly from the content Frame

    property var attendanceResult: ({}) // The full attendance result object
    property string studentId: ""       // The specific student ID to display
    property var timelineModel: []      // A model including data blocks and gaps for tooltips

    readonly property var currentStudentResult: attendanceResult.results && attendanceResult.results[studentId]
                                                ? attendanceResult.results[studentId]
                                                : null
    readonly property real totalDuration: attendanceResult.lesson_end > attendanceResult.lesson_start
                                          ? (attendanceResult.lesson_end - attendanceResult.lesson_start)
                                          : 1

    // When the attendance data changes, rebuild the timeline model to include gaps
    onCurrentStudentResultChanged: {
        var newModel = [];
        if (!currentStudentResult || !currentStudentResult.per_block) {
            timelineModel = [];
            return;
        }

        var blocks = currentStudentResult.per_block;
        var lastEndTime = 0;

        for (var i = 0; i < blocks.length; i++) {
            var block = blocks[i];

            // Skip blocks with invalid start times (like the uint64_max value from the log)
            if (block.start_ms > totalDuration) continue;
            if (block.end_ms < block.start_ms) continue;

            // Check for a gap between the last block and this one
            if (block.start_ms > lastEndTime) {
                newModel.push({
                    isGap: true,
                    label: "NO_INFO",
                    start_ms: lastEndTime,
                    end_ms: block.start_ms
                });
            }

            // Add the actual data block
            newModel.push({
                isGap: false,
                label: block.label,
                start_ms: block.start_ms,
                end_ms: block.end_ms
            });

            lastEndTime = block.end_ms;
        }

        // Check for a final gap at the end of the lesson
        if (lastEndTime < totalDuration) {
            newModel.push({
                isGap: true,
                label: "NO_INFO",
                start_ms: lastEndTime,
                end_ms: totalDuration
            });
        }

        timelineModel = newModel;
        barCanvas.requestPaint(); // Redraw the canvas
    }

    function blockColor(label) {
        if (label === "NO_CAMERA") return "black";
        if (label === "NO_FACE") return "red";
        if (label === "OPEN" || label === "NOT_OPEN") return "blue";
        return "grey";
    }

    Frame {
        id: frame
        Layout.fillWidth: true
        padding: 10

        ColumnLayout {
            width: parent.width
            spacing: 10

            Label {
                text: "<b>학생 ID:</b> " + studentId
                font.pixelSize: 16
            }

            Canvas {
                id: barCanvas
                Layout.fillWidth: true
                height: 30

                onPaint: {
                    var ctx = getContext("2d");
                    ctx.save();
                    ctx.clearRect(0, 0, width, height);

                    // Draw background
                    ctx.fillStyle = "#eeeeee";
                    ctx.fillRect(0, 0, width, height);

                    if (!timelineModel) return;

                    // Draw only the data blocks, not the gaps
                    for (var i = 0; i < timelineModel.length; i++) {
                        var block = timelineModel[i];
                        if (block.isGap) continue;

                        var blockStartTime = block.start_ms;
                        var blockDuration = block.end_ms - block.start_ms;

                        var x = (blockStartTime / totalDuration) * width;
                        var w = (blockDuration / totalDuration) * width;

                        ctx.fillStyle = blockColor(block.label);
                        ctx.fillRect(x, 0, w, height);
                    }
                    ctx.restore();
                }

                // This Repeater covers the entire timeline, including gaps, for tooltips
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

            Label {
                Layout.alignment: Qt.AlignRight
                text: "<b>판정:</b> " + (currentStudentResult ? currentStudentResult.status : "데이터 없음")
                font.pixelSize: 18
                color: {
                    if (!currentStudentResult) return "black";
                    switch (currentStudentResult.status) {
                        case "present": return "green";
                        case "late": return "orange";
                        case "early_exit": return "darkorange";
                        case "absent": return "red";
                        default: return "black";
                    }
                }
            }
        }
    }
}
