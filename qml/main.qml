import QtQuick
import QtQuick.Controls
import QtQuick.Window

ApplicationWindow {
    id: appWindow
    width: appView.currentView ? appView.currentView.preferredWidth : 400
    height: appView.currentView ? appView.currentView.preferredHeight : 300
    visible: true
    title: "Rclass Control"

    AppView {
        id: appView
        anchors.fill: parent
    }
}
