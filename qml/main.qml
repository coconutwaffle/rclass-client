import QtQuick 2.15
import QtQuick.Controls 2.15

ApplicationWindow {
    id: appWindow
    // 현재 로드된 뷰의 선호 크기에 창 크기를 바인딩합니다.
    // 뷰가 아직 로드되지 않은 경우(null) 기본 크기를 사용합니다.
    width: appView.currentView ? appView.currentView.preferredWidth : 400
    height: appView.currentView ? appView.currentView.preferredHeight : 300
    visible: true
    title: "Rclass Control"

    // 창 크기가 변경될 때 화면 중앙에 위치하도록 설정
    x: (Screen.width - width) / 2
    y: (Screen.height - height) / 2

    AppView {
        id: appView
        anchors.fill: parent
    }
}