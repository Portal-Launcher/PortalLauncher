import QtQuick
import Portal

// What a launch is doing, worked out once so every Play in the window says it the
// same way: Home's banner, a Library card, the instance page, a Join on Friends and
// the top bar. Give it the instance; everything else follows from the launcher.
//   idle       nothing is happening
//   starting   from the press until the game window is up; stage and progress are real
//   running    the game is up
//   failed     the start ended without the game (for a few seconds, then idle)
//   cancelled  somebody stopped the start (for a moment, then idle)
QtObject {
    id: launch

    property var instance: null

    readonly property bool starting: instance !== null && instance.launching === true
    readonly property bool running: instance !== null && instance.running === true
    // Older stand-ins (the create dialog's preview) have no such property.
    readonly property string ended: instance !== null && instance.launchEnd !== undefined ? instance.launchEnd : ""
    readonly property string phase: running ? "running" : starting ? "starting" : ended.length > 0 ? ended : "idle"
    readonly property bool busy: starting || running
    readonly property real progress: starting ? Math.max(0, Math.min(1, instance.progress)) : 0
    // The first moments, and steps that do not count, have nothing to measure yet.
    readonly property bool measured: progress > 0.004
    readonly property string stage: starting && instance.stage.length > 0 ? instance.stage : qsTr("Getting ready")
    readonly property string percent: measured ? qsTr("%1%").arg(Math.round(progress * 100)) : ""
    readonly property string word: {
        switch (phase) {
        case "running": return qsTr("Playing")
        case "starting": return qsTr("Starting")
        case "failed": return qsTr("Didn't start")
        case "cancelled": return qsTr("Cancelled")
        default: return qsTr("Play")
        }
    }
    readonly property string reason: phase === "failed" && instance.launchEndDetail ? instance.launchEndDetail : ""
    // A line that says all of it, for a tip or a screen reader.
    readonly property string sentence: {
        switch (phase) {
        case "running": return qsTr("Playing. Press to stop the game.")
        case "starting": return percent.length > 0 ? qsTr("%1, %2. Press to cancel.").arg(stage).arg(percent) : qsTr("%1. Press to cancel.").arg(stage)
        case "failed": return reason.length > 0 ? qsTr("Didn't start: %1").arg(reason) : qsTr("Didn't start. The log says why.")
        case "cancelled": return qsTr("Cancelled")
        default: return ""
        }
    }
    readonly property color tone: phase === "running" ? Theme.positive : phase === "failed" ? Theme.danger : phase === "starting" ? Theme.accent : Theme.textDim
}
