import QtQuick
import Portal
import Portal.Backend

// A run of updates file by file, from the Content tab: the same list the queue
// shows, with each file's progress and what can be done about it. It can be
// closed at any time; the run carries on in the queue.
Dialog {
    id: runView

    property var job: null
    property var instance: null

    readonly property bool live: job !== null && (job.phase === "working" || job.phase === "queued" || job.phase === "blocked")

    objectName: "updatesRun"
    width: Math.min(720, parent ? parent.width - 48 : 720)
    title: {
        const j = job
        if (!j)
            return qsTr("Updates")
        if (j.phase === "done")
            return j.doneFiles === 1 ? qsTr("1 mod updated") : qsTr("%1 mods updated").arg(j.doneFiles)
        if (j.phase === "failed")
            return j.doneFiles > 0 ? qsTr("%1 updated, %2 did not").arg(j.doneFiles).arg(j.failedFiles) : qsTr("Nothing was updated")
        if (j.phase === "blocked")
            return qsTr("Waiting for files from your browser")
        if (j.waitingFor === "game")
            return qsTr("Waiting for %1 to close").arg(instance ? instance.name : "")
        if (j.waitingFor === "internet")
            return qsTr("Waiting for the internet")
        if (j.paused)
            return qsTr("Paused")
        return j.files.length === 1 ? qsTr("Updating 1 mod") : qsTr("Updating %1 mods").arg(j.files.length)
    }
    subtitle: {
        const j = job
        if (!j)
            return ""
        if (j.waitingFor === "game")
            return qsTr("The new files are fetched and checked. They go in as soon as the game is closed; nothing has been touched yet.")
        if (j.waitingFor === "internet" && j.phase !== "done" && j.phase !== "failed")
            return qsTr("What is fetched already is kept. The rest follows by itself once you are back online, and nothing in the instance has been touched.")
        if (j.phase === "done" || j.phase === "failed")
            return j.doneFiles > 0 ? qsTr("History on the Content tab puts every one of them back in one step.") : qsTr("The instance is exactly as it was.")
        return qsTr("Each file is fetched and checked first; a mod's old file is only set aside once its new one is ready. A failure or a cancel leaves that mod as it was.")
    }

    DiscoverQueueFiles {
        width: parent.width
        job: runView.job
        visibleRows: Math.max(4, Math.min(9, Math.floor(((runView.parent ? runView.parent.height : 700) - 260) / 50)))
    }

    actions: [
        Button {
            objectName: "runClose"
            variant: runView.live ? "secondary" : "primary"
            text: runView.live ? qsTr("Hide") : qsTr("Done")
            onClicked: runView.close()
        }
    ]
}
