import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Window 2.15

ApplicationWindow {
    id: appWindow
    width: appView.currentView ? appView.currentView.preferredWidth : 400
    height: appView.currentView ? appView.currentView.preferredHeight : 300
    visible: true
    title: "Rclass Control"

    // 창 크기가 변경될 때 화면 중앙으로 '한 번만' 위치를 설정합니다.
    // 이렇게 하면 사용자가 창을 자유롭게 이동시킬 수 있습니다.
    onWidthChanged: {
        x = (Screen.width - width) / 2
    }
    onHeightChanged: {
        y = (Screen.height - height) / 2
    }

    AppView {
        id: appView
        anchors.fill: parent
    }
}
