import QtQuick
import Portal
import Portal.Backend

// What a launch is doing, worked out once so every Play in the window says it the
// same way: Home's banner, a Library card, the instance page, a Join on Friends and
// the top bar. Give it the instance; everything else follows from the launcher.
//   idle       nothing is happening
//   starting   from the press until the game window is up; stage and progress are real
//   running    the game is up
//   aside      the game stands still until Continue; the instance itself is still running
//   failed     the start ended without the game (for a few seconds, then idle)
//   cancelled  somebody stopped the start (for a moment, then idle)
// While idle, `blocked` says a press could not start the game as things are (no account,
// or the default one has to sign in again); the big Play buttons say it before the press.
QtObject {
    id: launch

    property var instance: null

    readonly property bool starting: instance !== null && instance.launching === true
    readonly property string asideState: instance !== null && instance.asideState !== undefined ? instance.asideState : ""
    readonly property bool aside: asideState === "aside"
    readonly property bool goingAside: asideState === "going"
    readonly property bool running: instance !== null && instance.running === true && !aside
    // Older stand-ins (the create dialog's preview) have no such property.
    readonly property string ended: instance !== null && instance.launchEnd !== undefined ? instance.launchEnd : ""
    readonly property string phase: aside ? "aside" : running ? "running" : starting ? "starting" : ended.length > 0 ? ended : "idle"
    // { what, word, title, detail, fix, fixLabel, accountId } from the library, or empty.
    readonly property var block: instance !== null && instance.launchEnd !== undefined && Library.playBlock ? Library.playBlock : ({})
    readonly property bool blocked: phase === "idle" && block.word !== undefined && block.word.length > 0
    // The one thing that fixes a start that did not happen: "signIn", "signInAgain", "java", "memory"...
    readonly property string fix: phase === "failed" && instance.launchEndFix ? instance.launchEndFix : blocked ? block.fix : ""
    readonly property string fixLabel: phase === "failed" && instance.launchEndFixLabel ? instance.launchEndFixLabel : blocked ? block.fixLabel : ""
    readonly property bool busy: starting || running
    readonly property real progress: starting ? Math.max(0, Math.min(1, instance.progress)) : 0
    // The first moments, and steps that do not count, have nothing to measure yet.
    readonly property bool measured: progress > 0.004
    readonly property string stage: starting && instance.stage.length > 0 ? instance.stage : qsTr("Getting ready")
    readonly property string percent: measured ? qsTr("%1%").arg(Math.round(progress * 100)) : ""
    readonly property string word: {
        switch (phase) {
        case "aside": return qsTr("Continue")
        case "running": return goingAside ? qsTr("Setting aside") : qsTr("Playing")
        case "starting": return qsTr("Starting")
        case "failed": return qsTr("Didn't start")
        case "cancelled": return qsTr("Cancelled")
        default: return blocked ? block.word : qsTr("Play")
        }
    }
    readonly property string reason: phase === "failed" && instance.launchEndDetail ? instance.launchEndDetail : ""
    // A line that says all of it, for a tip or a screen reader.
    readonly property string sentence: {
        switch (phase) {
        case "aside": return qsTr("Set aside. Press to go on where you were.")
        case "running": return qsTr("Playing. Press to stop the game.")
        case "starting": return percent.length > 0 ? qsTr("%1, %2. Press to cancel.").arg(stage).arg(percent) : qsTr("%1. Press to cancel.").arg(stage)
        case "failed": return reason.length > 0 ? qsTr("Didn't start: %1").arg(reason) : qsTr("Didn't start. The log says why.")
        case "cancelled": return qsTr("Cancelled")
        default: return blocked ? qsTr("%1. %2").arg(block.title).arg(block.detail) : ""
        }
    }
    readonly property color tone: phase === "running" || phase === "aside" ? Theme.text : phase === "failed" ? Theme.danger : phase === "starting" ? Theme.accent : Theme.textDim
}
