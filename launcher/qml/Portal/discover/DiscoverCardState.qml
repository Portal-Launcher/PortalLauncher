import QtQuick
import Portal
import Portal.Backend
import "DiscoverUtil.js" as Util

// Works out what a result can do right now, for the place it would be
// installed to: the instance Discover was opened for, or nowhere in particular.
QtObject {
    id: card

    property var hit: null
    property string contextId: ""

    readonly property bool pack: hit !== null && hit.type === "modpack"
    readonly property string target: pack ? "" : contextId
    readonly property var job: hit ? Discover.jobFor(hit.id, target) : null
    readonly property var info: hit ? Discover.status(hit.id, target) : ({ state: "available", count: 0 })

    // install, pick, installed, update, incompatible, queued, working, failed
    readonly property string kind: {
        if (job !== null && (job.phase === "failed" || job.phase === "queued" || job.phase === "working"))
            return job.phase
        if (info.state !== "available")
            return info.state
        return pack || contextId !== "" ? "install" : "pick"
    }
    readonly property bool actionable: kind === "install" || kind === "pick" || kind === "update"
    readonly property var plan: hit !== null && actionable ? Discover.plan(hit.id, target, "") : null
    readonly property var requires: plan ? plan.requires.map(r => r.title) : []
    readonly property int ownedCount: info.count || 0
    readonly property bool justAdded: job !== null && job.phase === "done" && !pack && contextId === ""

    readonly property string buttonText: {
        switch (kind) {
        case "update": return qsTr("Update")
        case "failed": return qsTr("Retry")
        case "pick": return qsTr("Add to instance")
        default: return qsTr("Install")
        }
    }

    // The line under the button: what else happens, or where things stand.
    readonly property string caption: {
        const j = job
        switch (kind) {
        case "install":
            if (pack)
                return qsTr("Creates a new instance")
            return requires.length > 0 ? qsTr("Also installs %1").arg(Util.names(requires)) : ""
        case "pick":
            if (justAdded && j)
                return qsTr("Added to %1").arg(j.instanceName)
            if (ownedCount > 0)
                return ownedCount === 1 ? qsTr("In 1 of your instances") : qsTr("In %1 of your instances").arg(ownedCount)
            return requires.length > 0 ? qsTr("Needs %1").arg(Util.names(requires)) : ""
        case "update":
            return qsTr("%1 to %2").arg(info.installed).arg(info.latest)
        case "installed":
            return (pack ? info.instanceName : info.installed) || ""
        case "incompatible":
            return info.detail || ""
        case "queued":
            if (!j)
                return ""
            return j.instanceName !== "" ? qsTr("For %1").arg(j.instanceName) : qsTr("Waiting for its turn")
        case "working":
            if (!j)
                return ""
            if (j.alsoInstalls.length > 0)
                return qsTr("With %1").arg(Util.names(j.alsoInstalls))
            return j.instanceName !== "" && contextId === "" ? qsTr("To %1").arg(j.instanceName) : ""
        case "failed":
            return j ? j.error : ""
        }
        return ""
    }

    readonly property string statusText: {
        switch (kind) {
        case "installed": return pack ? qsTr("In your library") : qsTr("Installed")
        case "incompatible": return info.reason || ""
        case "queued": return qsTr("Queued")
        case "working": return job ? job.stage : ""
        case "failed": return qsTr("Install failed")
        }
        return ""
    }
    readonly property real progress: job ? job.progress : 0
}
