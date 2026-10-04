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

    // The scripted runs of the launcher (Launcher_UI_DRIVER) call this; see
    // lab() in Main for the commands.
    function lab(command) {
        return main.lab(command)
    }

    // The saved appearance reaches Theme before the first frame and follows the settings
    // after that. A look picked somewhere else (the command palette) is written back,
    // so it is still there after a restart.
    Binding { target: Theme; property: "dark"; value: Settings.dark }
    Binding { target: Theme; property: "accent"; value: Settings.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Settings.reduceMotion }
    Connections {
        target: Theme
        function onDarkChanged() {
            if (Theme.dark !== Settings.dark)
                Settings.theme = Theme.dark ? "dark" : "light"
        }
    }
    // A backend object can ask for a page: the wardrobe's sign-in button opens the accounts section.
    Connections {
        target: App
        function onNavigateRequested(page, args) {
            main.go(page, args)
        }
    }

    Main {
        id: main
        anchors.fill: parent
        // How the sidebar starts; Ctrl+B and its button take over from there.
        sidebarPinnedOpen: !Settings.sidebarCollapsed
    }
}
