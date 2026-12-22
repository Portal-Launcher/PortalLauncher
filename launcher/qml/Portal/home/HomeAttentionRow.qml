import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords

// One thing that wants a decision, with the one action that settles it.
// item.kind: crash, crashes, invite, invites, updates (mod updates), update and
// updatePacks (a modpack has a newer version), disk, account (Play cannot start until somebody signs in),
// portalCrash (Portal itself closed unexpectedly last time).
HomeRow {
    id: row

    property var item: null

    signal acted()

    readonly property string kind: item ? item.kind : ""
    readonly property var invite: kind === "invite" ? item.invite : null
    readonly property var instance: kind === "crash" || kind === "update" ? Library.byId(item.instanceId) : null
    readonly property bool working: {
        if (kind !== "updates")
            return (invite !== null && invite.state === "installing") || javaWorking
        const r = Updates.revision
        return item.ids.some(id => Updates.runFor(id) !== null)
    }
    readonly property real progress: kind === "updates" ? 0 : invite ? invite.progress : javaWorking ? Math.max(0, java.progress) : 0

    // A crash: the same reading of it as the instance's Overview, and the same first way out (CrashLadder).
    // The page keeps one reader per crashed instance, so a row made again does not read the files again.
    property var health: null
    readonly property var crash: health ? health.crash : null
    readonly property var way: health && crash !== null && health.crashActions.length > 0 ? health.crashActions[0] : null
    readonly property var java: way !== null && way.key === "getJava" ? health.javaFetch : ({})
    readonly property bool javaWorking: InstanceWords.javaFetching(java)
    readonly property bool javaFailed: java.state === "failed"

    function gigabytes(bytes) {
        return qsTr("%1 GB").arg((bytes / 1e9).toLocaleString(Qt.locale(), "f", 1))
    }

    readonly property string iconName: {
        switch (kind) {
        case "crash":
        case "crashes":
        case "portalCrash": return "triangle-alert"
        case "invites": return "mail"
        case "updates":
        case "update":
        case "updatePacks": return "arrow-up"
        case "disk": return "hard-drive"
        case "account": return "log-in"
        default: return "mail"
        }
    }
    readonly property color tone: kind === "crash" || kind === "crashes" || kind === "portalCrash" ? Theme.danger : kind === "disk" || kind === "account" ? Theme.warning : Theme.textMuted

    readonly property string title: {
        switch (kind) {
        // The name leads, so a long one is cut at its own end and the red mark says what happened.
        case "crash": return instance ? instance.name : ""
        case "crashes": return qsTr("%1 instances crashed last time").arg(item.count)
        case "portalCrash": return qsTr("Portal closed unexpectedly")
        case "invite":
            if (invite.state === "installed")
                return qsTr("%1 is ready").arg(invite.pack)
            if (invite.state === "failed")
                return qsTr("%1 could not be set up").arg(invite.pack)
            // Modrinth does not always say who sent an invite.
            return String(invite.from || "").length > 0 ? qsTr("%1 invited you to %2").arg(invite.from).arg(invite.pack)
                                                       : qsTr("You are invited to %1").arg(invite.pack)
        case "invites": return qsTr("%1 pack invites waiting").arg(item.count)
        case "updates": return item.instances === 1
                ? Format.count(item.updates, qsTr("1 mod update"), qsTr("%1 mod updates"))
                : qsTr("%1 in %2 instances").arg(Format.count(item.updates, qsTr("1 update"), qsTr("%1 updates"))).arg(item.instances)
        case "update": return instance ? qsTr("%1 has a pack update").arg(instance.name) : ""
        case "updatePacks": return qsTr("%1 packs have an update").arg(item.count)
        case "disk": return qsTr("%1 left on %2").arg(gigabytes(item.freeBytes)).arg(item.drive)
        case "account": return item.block.title
        default: return ""
        }
    }
    readonly property string detail: {
        switch (kind) {
        case "crash":
            if (javaWorking || javaFailed)
                return InstanceWords.javaFetchLine(java)
            // When, and what the log says once it has been read.
            return crash !== null && String(crash.cause || "").length > 0 ? qsTr("Crashed %1. %2").arg(Format.ago(item.when).toLowerCase()).arg(crash.cause)
                                                                         : qsTr("Crashed %1").arg(Format.ago(item.when).toLowerCase())
        case "crashes": return item.names
        // When, and the reading of it in a few words.
        case "portalCrash": return String(item.crash.cause || "").length > 0 ? qsTr("%1. %2").arg(Format.ago(item.when)).arg(item.crash.cause)
                                                                           : Format.ago(item.when)
        case "invite":
            if (invite.state === "installing")
                return invite.stage
            if (invite.state === "installed")
                return qsTr("It is in your library now.")
            if (invite.state === "failed")
                return invite.error.length > 0 ? invite.error : qsTr("The install stopped before it finished.")
            // An invite can arrive before the pack has been read, so only what is known is said.
            const known = []
            const game = [String(invite.loader || ""), String(invite.mcVersion || "")].filter(part => part.length > 0).join(" ")
            if (game.length > 0)
                known.push(game)
            if (invite.modCount > 0)
                known.push(Format.count(invite.modCount, qsTr("1 mod"), qsTr("%1 mods")))
            return known.length > 0 ? known.join(", ") : qsTr("A shared pack")
        case "invites": return item.names
        case "updates": return working ? qsTr("Updating now; the queue has each file") : (item.names || "")
        case "update": return item.version ? qsTr("Version %1 is ready.").arg(item.version) : qsTr("A newer version of the pack is out.")
        case "updatePacks": return item.names
        case "disk":
            // How much could be given back is only known when something measured it.
            return item.reclaimableBytes > 0 ? qsTr("Old logs, crash reports and unused game versions take %1.").arg(gigabytes(item.reclaimableBytes))
                                             : qsTr("Find mods and packs stored twice and make room.")
        case "account": return item.block.detail
        default: return ""
        }
    }
    readonly property string action: {
        switch (kind) {
        case "crash": return javaWorking ? qsTr("Cancel") : javaFailed ? qsTr("Try again") : way !== null ? way.label : qsTr("See what went wrong")
        case "portalCrash": return qsTr("See what happened")
        case "crashes":
        case "updatePacks":
        case "invites": return qsTr("Review")
        case "invite": return invite.state === "installed" ? qsTr("Open") : invite.state === "failed" ? qsTr("Try again") : qsTr("Join pack")
        case "update": return qsTr("Update")
        case "updates": return qsTr("Update all")
        case "disk": return qsTr("Free up space")
        case "account": return item.block.fixLabel
        default: return ""
        }
    }

    // The keyboard's press. It waits, as the button does, while the row is working.
    function press() {
        if (button.enabled)
            row.acted()
    }

    // Portal's own sentences are read whole, on a second line where one is not enough; names of mods and packs are
    // a list, and a list is cut.
    readonly property bool sentence: kind === "account" || kind === "disk"
    readonly property bool tall: sentence && detailText.lineCount > 1

    implicitHeight: tall ? 78 : 60
    // The row does not take clicks, its button does; assistive tools press the row.
    clickable: false
    inner: button
    onActivated: row.acted()

    Accessible.role: Accessible.ListItem
    Accessible.name: title
    Accessible.description: detail

    Loader {
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        sourceComponent: row.invite && String(row.invite.from || "").length > 0 ? face : tile

        Component {
            id: face
            HomeFace {
                size: 36
                name: row.invite ? row.invite.from : ""
                image: row.invite && row.invite.fromAvatar ? row.invite.fromAvatar : ""
            }
        }
        Component {
            id: tile
            Rectangle {
                radius: Theme.radius
                color: Theme.raised
                border.width: 1
                border.color: Theme.line

                Icon {
                    anchors.centerIn: parent
                    name: row.iconName
                    size: 17
                    color: row.tone
                }
            }
        }
    }

    Label {
        id: titleText
        x: 58
        // With the list's rows all as tall as the tallest, the words stay in the middle of theirs.
        y: Math.round((row.height - 21 - detailText.height) / 2) - 2
        width: Math.max(40, button.x - 14 - x)
        text: row.title
        role: "strong"
    }
    Label {
        id: detailText
        x: 58
        y: titleText.y + 21
        width: Math.max(40, button.x - 14 - x)
        text: row.detail
        role: "small"
        tabular: true
        color: Theme.textMuted
        wrapMode: row.sentence ? Text.WordWrap : Text.NoWrap
        maximumLineCount: row.sentence ? 2 : 1
    }

    ProgressBar {
        visible: row.working
        x: 58
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 3
        width: Math.max(40, button.x - 14 - x)
        height: 3
        indeterminate: row.javaWorking && !(row.java.progress >= 0)
        value: row.progress
    }

    Button {
        id: button
        objectName: "homeAttention-" + row.kind
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        size: "sm"
        // A fix names a mod, which can be long; the words beside it keep at least half the row.
        width: Math.min(implicitWidth, Math.round(row.width * 0.46))
        variant: row.javaWorking ? "ghost" : "secondary"
        text: row.action
        busy: row.working && !row.javaWorking
        // A Java on its way can be stopped from the row.
        enabled: !row.working || row.javaWorking
        focusPolicy: Qt.NoFocus
        onClicked: row.acted()
        Accessible.onPressAction: clicked()
    }
}
