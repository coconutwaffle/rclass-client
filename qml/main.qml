import QtQuick
import QtQuick.Controls
import QtQuick.Window

ApplicationWindow {
    id: appWindow
    
    // Bind window size to the preferred size of the current view in AppView
    width: appView.currentViewWidth
    height: appView.currentViewHeight
    
    visible: true
    title: "Rclass 컨트롤"

    // Animate window resizing for a smoother user experience
    Behavior on width { NumberAnimation { duration: 200; easing.type: Easing.InOutQuad } }
    Behavior on height { NumberAnimation { duration: 200; easing.type: Easing.InOutQuad } }

    AppView {
        id: appView
        anchors.fill: parent
    }
}