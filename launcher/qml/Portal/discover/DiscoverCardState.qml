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
    // The backend's answers are function calls; `queue` and `revision` say when to ask again.
    readonly property var job: Discover.queue.length > 0 && hit ? Discover.jobFor(hit.id, target) : null
    readonly property var info: Discover.revision >= 0 && hit ? Discover.status(hit.id, target) : ({ state: "available", count: 0 })

    // install, pick, installed, update, incompatible, queued, working, blocked, failed
    readonly property string kind: {
        if (job !== null && (job.phase === "failed" || job.phase === "queued" || job.phase === "working" || job.phase === "blocked"))
            return job.phase
        if (info.state !== "available")
            return info.state
        return pack || contextId !== "" ? "install" : "pick"
    }
    readonly property bool actionable: kind === "install" || kind === "pick" || kind === "update"
    // Pressing the main button does something other than retry.
    readonly property bool primary: actionable || kind === "blocked"
    readonly property var plan: Discover.revision >= 0 && hit !== null && actionable && !(pack && kind === "update") ? Discover.plan(hit.id, target, "") : null
    readonly property var requires: plan ? plan.requires.map(r => r.title).filter(t => t !== "") : []
    readonly property int ownedCount: info.count || 0
    readonly property bool justAdded: job !== null && job.phase === "done" && job.kind === "install" && !pack && contextId === ""
    readonly property bool packUpdate: pack && kind === "update"
    readonly property var manual: job !== null && job.phase === "blocked" ? job.manual : []
    readonly property int manualTotal: manual.filter(f => f.state !== "skipped" && !f.optional).length
    readonly property int manualHave: manual.filter(f => f.state === "found" && !f.optional).length

    readonly property string buttonText: {
        switch (kind) {
        case "update": return pack ? qsTr("Update to %1").arg(Util.versionLabel(info.latest)) : qsTr("Update")
        case "failed": return qsTr("Try again")
        case "pick": return qsTr("Add to instance")
        case "blocked": return qsTr("Get files")
        }
        // What the button takes: a pack names its version, a mod counts what comes along.
        if (pack && plan && plan.versionNumber)
            return qsTr("Install %1").arg(Util.versionLabel(plan.versionNumber))
        if (!pack && requires.length > 0)
            return requires.length === 1 ? qsTr("Install with 1 more") : qsTr("Install with %1 more").arg(requires.length)
        return qsTr("Install")
    }

    // The line under the button: what else happens, or where things stand.
    readonly property string caption: {
        const j = job
        switch (kind) {
        case "install":
            // What a pack makes is said once above the results, not on every card.
            if (pack)
                return plan && plan.mcVersion ? (plan.loader ? qsTr("Minecraft %1, %2").arg(plan.mcVersion).arg(plan.loader) : qsTr("Minecraft %1").arg(plan.mcVersion)) : ""
            return requires.length > 0 ? qsTr("Also installs %1").arg(Util.names(requires)) : ""
        case "pick":
            if (justAdded && j)
                return qsTr("Added to %1").arg(j.instanceName)
            if (ownedCount > 0)
                return ownedCount === 1 ? qsTr("In 1 of your instances") : qsTr("In %1 of your instances").arg(ownedCount)
            return requires.length > 0 ? qsTr("Needs %1").arg(Util.names(requires)) : ""
        case "update":
            if (pack)
                return qsTr("You have %1").arg(info.installed)
            // Boiled down to what differs, the way the instance's review says it.
            const said = Updates.sayChange(info.installed, info.latest, hit ? hit.title : "")
            return qsTr("%1 to %2").arg(said.from).arg(said.to)
        case "installed":
            return (pack ? info.instanceName : info.installed) || ""
        case "incompatible":
            return info.detail || ""
        case "queued":
            if (!j)
                return ""
            if (j.waitingFor === "internet")
                return qsTr("Goes on by itself once you are back online")
            return j.instanceName !== "" ? qsTr("For %1").arg(j.instanceName) : qsTr("Waiting for its turn")
        case "working":
            if (!j)
                return ""
            if (j.kind === "update")
                return qsTr("%1 to %2").arg(Updates.sayChange(j.fromVersion, j.versionNumber, j.title).from).arg(Updates.sayChange(j.fromVersion, j.versionNumber, j.title).to)
            if (j.kind === "rollback")
                return qsTr("Back to %1").arg(j.versionNumber)
            if (j.alsoInstalls.length > 0)
                return qsTr("With %1").arg(Util.names(j.alsoInstalls))
            return j.instanceName !== "" && contextId === "" ? qsTr("To %1").arg(j.instanceName) : ""
        case "blocked":
            return manualTotal === 1 ? qsTr("1 file to download by hand") : qsTr("%1 of %2 files found").arg(manualHave).arg(manualTotal)
        case "failed":
            return j ? j.error : ""
        }
        return ""
    }

    readonly property string statusText: {
        switch (kind) {
        case "installed": return pack ? qsTr("In your library") : qsTr("Installed")
        case "incompatible": return info.reason || ""
        case "queued": return job && job.waitingFor === "internet" ? qsTr("Waiting for internet") : qsTr("Queued")
        case "working": return job ? Util.stageTitle(job.stage) : ""
        case "blocked": return qsTr("Waiting for files")
        case "failed": return job && job.kind === "update" ? qsTr("Update failed") : qsTr("Install failed")
        }
        return ""
    }
    readonly property real progress: job ? job.progress : 0
}
