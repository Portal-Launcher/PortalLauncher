import QtQuick
import QtQuick.Window
import Portal
import Portal.Backend

// The launcher's main window. The lab uses its own window (lab.qml) so it
// can hide itself; this one is what ships.
Window {
    id: window

    // Where the window was the last time it was neither maximized nor
    // minimized. The launcher saves this, not the maximized size.
    property rect normalGeometry: Qt.rect(x, y, width, height)
    property bool startMaximized: false

    function remember() {
        if (visibility === Window.Windowed)
            normalGeometry = Qt.rect(x, y, width, height)
    }

    width: 1280
    height: 800
    minimumWidth: 960
    minimumHeight: 600
    visible: false
    color: Theme.sunken
    title: qsTr("Portal Launcher")

    onXChanged: remember()
    onYChanged: remember()
    onWidthChanged: remember()
    onHeightChanged: remember()

    Main {
        anchors.fill: parent
    }
}
