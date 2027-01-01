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
            return qsTr("%Ln mods updated", "", j.doneFiles)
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
        return qsTr("Updating %Ln mods", "", j.files.length)
    }
    subtitle: {
        const j = job
        if (!j)
            return ""
        if (j.waitingFor === "game")
            return qsTr("The new files are downloaded and will be installed when the game closes.")
        if (j.waitingFor === "internet" && j.phase !== "done" && j.phase !== "failed")
            return qsTr("Files already downloaded are kept, and the rest download when you're back online. Nothing in the instance has changed yet.")
        if (j.phase === "done" || j.phase === "failed")
            return j.doneFiles > 0 ? qsTr("You can undo this from History on the Content tab.") : qsTr("Nothing in the instance was changed.")
        return qsTr("Each file is downloaded and checked before it replaces the old one. If an update fails or you cancel it, that mod doesn't change.")
    }

    DiscoverQueueFiles {
        width: parent.width
        job: runView.job
        visibleRows: Math.max(4, Math.min(9, Math.floor(((runView.parent ? runView.parent.height : 700) - 260) / 50)))
    }

    actions: [
        Button {
            objectName: "runRestart"
            visible: runView.job !== null && runView.job.waitingFor === "game" && runView.instance !== null && runView.instance.running
            enabled: visible && !runView.instance.closing
            variant: "primary"
            iconName: "rotate-ccw"
            text: qsTr("Restart the game")
            onClicked: {
                runView.close()
                Library.restart(runView.instance)
            }
        },
        Button {
            objectName: "runClose"
            variant: runView.live ? "secondary" : "primary"
            text: runView.live ? qsTr("Hide") : qsTr("Done")
            onClicked: runView.close()
        }
    ]
}
