import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    property var client
    radius: 8
    color: "#f7f7f7"
    border.color: "#d0d0d0"
    visible: client && client.isCreator
    implicitHeight: content.implicitHeight + 20

    // --- 로컬 상태 ---
    property bool lessonAvailable: false
    property bool lessonStarted: false
    property bool lessonEnded: false

    // 버튼 활성 조건
    readonly property bool canStartLesson: client && client.joined
                                          && client.isCreator
                                          && lessonAvailable
                                          && !lessonStarted
                                          && !lessonEnded
    readonly property bool canEndLesson:   client && client.joined
                                          && client.isCreator
                                          && lessonAvailable
                                          && lessonStarted
                                          && !lessonEnded

    signal started()
    signal ended()

    // ✅ 서버 상태 문자열을 로컬 플래그로 반영
    function applyLessonState(state) {
        switch ((state || "").toString()) {
        case "Not started":
            lessonAvailable = true
            lessonStarted = false
            lessonEnded = false
            console.log("Not started: " + state);
            break
        case "Started":
            lessonAvailable = true
            lessonStarted = true
            lessonEnded = false
            console.log("Started: " + state);
            break
        case "Ended":
            lessonAvailable = false    // 이번 조인에서 더 못 함
            lessonStarted = true
            lessonEnded = true
            console.log("Ended: " + state);
            break
        default:
            // 알 수 없는 상태면 안전하게 막아두기
            lessonAvailable = false
            lessonStarted = false
            lessonEnded = false
            console.log("unkown: " + state);
            break
        }
    }

    // ✅ 로드/표시 시 서버에서 상태 1회 조회
    function refreshLessonStateOnce() {
        if (!client || !client.lessonState) return
        var s = client.lessonState()   // C++ 쪽을 BlockingQueuedConnection으로 구현한 버전
        applyLessonState(s)
    }

    Component.onCompleted: refreshLessonStateOnce()
    onVisibleChanged: if (visible) refreshLessonStateOnce()

    // 에러 시 롤백 (그대로 유지)
    Connections {
        target: client
        function onErrorCode(err) {
            if (!err) return
            const f = (err.func || "").toString()
            if (f === "lessonStart") {
                root.lessonStarted = false
            } else if (f === "lessonEnd" || f === "llessonEnd") {
                root.lessonEnded = false
                root.lessonAvailable = true
            }
        }
    }

    // 콘텐츠
    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        Label { text: "Lesson Controls"; font.bold: true }

        Label {
            Layout.fillWidth: true
            text: root.lessonAvailable
                  ? (root.lessonStarted
                      ? (root.lessonEnded ? "완료됨" : "진행 중")
                      : "대기 중")
                  : "사용 불가 (이번 조인에서 이미 1회 사용)"
            color: root.lessonEnded ? "green" : (root.lessonStarted ? "orange" : "gray")
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Button {
                id: btnLessonStart
                text: "Lesson Start"
                Layout.fillWidth: true
                enabled: root.canStartLesson
                onClicked: {
                    if (!root.client || !root.client.lessonStart) return
                    root.client.lessonStart()
                    // optimistic → 에러에서 롤백
                    root.lessonStarted = true
                    root.started()
                }
            }

            Button {
                id: btnLessonEnd
                text: "Lesson End"
                Layout.fillWidth: true
                enabled: root.canEndLesson
                onClicked: {
                    if (!root.client || !root.client.lessonEnd) return
                    root.client.lessonEnd()
                    // optimistic → 에러에서 롤백
                    root.lessonEnded = true
                    root.lessonAvailable = false
                    root.ended()
                }
            }
        }
    }
}
