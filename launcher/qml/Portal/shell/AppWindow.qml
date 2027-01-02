import QtQuick
import QtQuick.Window
import Portal
import Portal.Backend
import "../Format.js" as Format

// The launcher's main window. The lab uses its own window (lab.qml) so it
// can hide itself; this one is what ships.
Window {
    id: window

    // Where the window was the last time it was neither maximized nor
    // minimized. The launcher saves this, not the maximized size.
    // The launcher sets it when it places the window, before the window shows.
    property rect normalGeometry
    property bool startMaximized: false

    // A maximize arrives as a move to the screen's corner first and the word
    // "maximized" after, so a new shape is kept only once the window has been
    // still for a moment and is still an ordinary window. Kept at once, the
    // screen's own size became the normal one, and the window came back from
    // maximized as large as the screen.
    function remember() {
        settle.restart()
    }

    Timer {
        id: settle
        interval: 250
        onTriggered: {
            if (window.visibility === Window.Windowed)
                window.normalGeometry = Qt.rect(window.x, window.y, window.width, window.height)
        }
    }

    // The edge Windows draws round the window, a shade off the window's own tone.
    function tintFrame() {
        App.tintFrame(Theme.mix(Theme.sunken, Theme.text, 0.1), Theme.dark)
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

    // Out of sight for a while, and back (Sleeper).
    function putAway() {
        main.putAway()
    }
    function takeOut() {
        main.takeOut()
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
            // After the tones that follow from it have changed too.
            Qt.callLater(window.tintFrame)
        }
    }
    // A backend object can ask for a page: the wardrobe's sign-in button opens the accounts section.
    Connections {
        target: App
        function onNavigateRequested(page, args) {
            main.go(page, args)
        }
    }

    // Closing while something on the activity list is not finished asks first. The
    // backend turns the close down by the same rule, so both agree on what happened.
    onClosing: close => {
        if (Activity.leaving || Activity.busy === 0)
            return
        close.accepted = false
        leaveAsk.active = true
        // Asked already, or stopping what the answer said to stop: a second try changes nothing.
        if (leaveAsk.item.visible)
            return
        leaveAsk.item.quitting = false
        leaveAsk.item.waiting = false
        leaveAsk.item.open()
    }
    // Once everything asked to stop has stopped, the window closes for good.
    Connections {
        target: Activity
        enabled: leaveAsk.active && (leaveAsk.item.quitting || leaveAsk.item.waiting)
        function onCountsChanged() {
            if (Activity.busy > 0)
                return
            // Later, not here: closing tears down what this handler belongs to.
            Qt.callLater(window.leaveNow)
        }
    }
    function leaveNow() {
        Activity.leaving = true
        // The question goes first and is let finish closing. A window that closes with it still
        // standing over it, or taken away while it is open, brings the launcher down with it.
        if (leaveAsk.item && leaveAsk.item.visible) {
            leaveAsk.item.leaving = true
            leaveAsk.item.close()
            return
        }
        window.close()
    }
    Loader {
        id: leaveAsk
        active: false
        sourceComponent: Dialog {
            id: ask

            // Stop them and quit was pressed; the jobs that cannot stop at once are finishing.
            property bool quitting: false
            // Everything has stopped and the window closes as soon as this has.
            property bool leaving: false
            // Close when it is done was pressed: nothing is stopped, and nobody has to sit here for it.
            property bool waiting: false
            property int tick: 0
            readonly property var titles: tick >= 0 && Activity.count >= 0 && Activity.busy >= 0 ? Activity.busyTitles() : []

            // Nothing but worlds on their way to Google Drive: that goes on the next time, so nothing is lost by closing.
            readonly property var uploading: SharedWorlds.drive.uploading || []
            readonly property bool onlyUploads: titles.length > 0 && titles.length === uploading.length

            // What says how long it takes counts down.
            Timer {
                interval: 1000
                repeat: true
                running: ask.visible
                onTriggered: ask.tick++
            }

            objectName: "leaveDialog"
            title: quitting ? qsTr("Stopping") : waiting ? qsTr("Closing when it's done") : qsTr("Still working")
            subtitle: waiting ? qsTr("Portal closes when this is done:")
                    : quitting ? qsTr("Portal closes when these have stopped. Anything unfinished is removed.")
                    : onlyUploads ? qsTr("%Ln worlds are still being saved to Google Drive. If you close now, the rest follows the next time you open Portal.", "", titles.length)
                               : Format.count(titles.length, qsTr("Closing now will stop this:"), qsTr("Closing now will stop these:"))
            dismissable: !quitting
            onClosed: {
                waiting = false
                if (leaving)
                    Qt.callLater(window.close)
                else
                    PortalUpdate.stay()
            }

            Repeater {
                model: ask.titles
                delegate: Label {
                    required property string modelData
                    width: parent ? parent.width : 0
                    text: modelData
                    role: "strong"
                    elide: Text.ElideRight
                }
            }

            actions: [
                Button {
                    objectName: "leaveStay"
                    text: qsTr("Stay")
                    enabled: !ask.quitting
                    onClicked: ask.close()
                },
                Button {
                    objectName: "leaveWhenDone"
                    visible: !ask.quitting && !ask.waiting
                    text: qsTr("Close when it's done")
                    onClicked: {
                        ask.waiting = true
                        if (Activity.busy === 0)
                            Qt.callLater(window.leaveNow)
                    }
                },
                Button {
                    objectName: "leaveStop"
                    variant: ask.onlyUploads ? "secondary" : "danger"
                    text: ask.onlyUploads ? qsTr("Close anyway") : qsTr("Stop them and quit")
                    busy: ask.quitting
                    enabled: !ask.quitting
                    onClicked: {
                        if (ask.onlyUploads) {
                            Qt.callLater(window.leaveNow)
                            return
                        }
                        ask.quitting = true
                        Activity.stopAll()
                        if (Activity.busy === 0) {
                            Qt.callLater(window.leaveNow)
                        }
                    }
                }
            ]
        }
    }

    Main {
        id: main
        anchors.fill: parent
        // How the sidebar starts; Ctrl+B and its button take over from there.
        sidebarPinnedOpen: !Settings.sidebarCollapsed
    }
}
