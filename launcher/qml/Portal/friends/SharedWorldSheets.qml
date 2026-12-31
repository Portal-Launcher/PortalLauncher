import QtQuick
import Portal
import Portal.Backend
import "../instance"
import "Social.js" as Social

// The windows of worlds friends keep going together, over any page. Each is made the first time it is needed. Cards
// and notices ask for them through ShareFlow.
Item {
    id: sheets

    // Said yes to carrying it: once the service has it, the question where it goes comes by itself.
    property string placing: ""

    function sheet(loader) {
        loader.active = true
        return loader.item
    }
    function show(id) {
        const world = SharedWorlds.world(id)
        if (world.id === undefined)
            return
        if (world.state === "question" || world.state === "over")
            sheet(ask).ask(id, world.state, null)
        else
            sheet(people).show(id)
    }
    function act(id, key) {
        switch (key) {
        case "drive": sheet(drive).show(id); break
        case "driveLeave": sheet(driveLeave).open(); break
        case "restDelete": deleteRest(id); break
        case "restStop": stopRest(id); break
        case "show": show(id); break
        case "play": SharedWorlds.play(id); break
        case "join": SharedWorlds.join(id); break
        case "again": SharedWorlds.again(id); break
        case "letGo": SharedWorlds.letGo(id); break
        case "add": {
            const world = SharedWorlds.world(id)
            Friends.add(world.who, world.whoId)
            break
        }
        default: sheet(ask).ask(id, key, null)
        }
    }

    // What lies in Google Drive of a world that ended. Only the account it lies in can delete it.
    function deleteRest(id) {
        const world = (SharedWorlds.drive.resting || []).find(one => one.id === id)
        if (!world)
            return
        if (world.here)
            askOnly(world, qsTr("Delete now"), !world.connected, () => SharedWorlds.dropRest(id))
        else if (world.connected && world.older > 0)
            sheet(rest).ask(qsTr("Delete the last copy in Google Drive?"), qsTr("The newest saves of %1 are already gone. If you delete this one too, the save from %2 is left only on this PC, and Portal can't get it back again.").arg(world.name).arg(Social.day(world.older)),
                            qsTr("Delete now"), () => SharedWorlds.dropRest(id))
        else if (world.connected)
            sheet(rest).ask(qsTr("Delete the copy in Google Drive for good?"), qsTr("After that, Portal can't get %1 back. Worlds on this PC stay as they are.").arg(world.name),
                            qsTr("Delete now"), () => SharedWorlds.dropRest(id))
        else
            sheet(rest).ask(qsTr("Connect Google Drive first"), qsTr("%1 is stored in the Google Drive of %2. Portal can only delete it while that account is connected.").arg(world.name).arg(world.address),
                            qsTr("Connect"), () => sheets.act("", "drive"), "primary")
    }

    // Stopped, the newest save isn't asked for any more. When there is an older one, they should know before it goes.
    function stopRest(id) {
        const world = (SharedWorlds.drive.resting || []).find(one => one.id === id)
        if (!world)
            return
        const until = Social.day(Math.max(world.until, Date.now() + 86400000))
        if (world.here)
            askOnly(world, qsTr("Stop and delete"), true, () => SharedWorlds.stopBack(id))
        else if (world.before > 0)
            sheet(rest).ask(qsTr("Stop getting %1 back?").arg(world.name), qsTr("Google Drive also has the save from %1. Both saves stay there until %2, and you can get them back until then.").arg(Social.day(world.before)).arg(until),
                            qsTr("Stop"), () => SharedWorlds.stopBack(id), "primary")
        else if (world.before < 0)
            sheet(rest).ask(qsTr("Stop getting %1 back?").arg(world.name), qsTr("Google Drive also has an older save. Both saves stay there until %1, and you can get them back until then.").arg(until),
                            qsTr("Stop"), () => SharedWorlds.stopBack(id), "primary")
        else
            SharedWorlds.stopBack(id)
    }
    // The newest lies on this PC in Portal's own folder, and nowhere else. An older one in Google Drive stays or goes with it.
    function askOnly(world, label, stays, run) {
        const until = Social.day(Math.max(world.until, Date.now() + 86400000))
        const day = world.before > 0 ? Social.day(world.before) : ""
        if (world.before && stays)
            return sheet(rest).ask(qsTr("Delete the newest save?"), day ? qsTr("The newest save of %1 is only on this PC, and Portal can't get it back after this. The save from %2 stays in Google Drive until %3, and you can get it back until then.").arg(world.name).arg(day).arg(until)
                                   : qsTr("The newest save of %1 is only on this PC, and Portal can't get it back after this. An older save stays in Google Drive until %2, and you can get it back until then.").arg(world.name).arg(until), label, run)
        if (world.before)
            return sheet(rest).ask(qsTr("Delete all saves of %1?").arg(world.name), day ? qsTr("The newest save of %1 is only on this PC. It's deleted together with the save from %2 in Google Drive, and Portal can't get the world back after this.").arg(world.name).arg(day)
                                   : qsTr("The newest save of %1 is only on this PC. It's deleted together with the older save in Google Drive, and Portal can't get the world back after this.").arg(world.name), label, run)
        sheet(rest).ask(qsTr("Delete the only copy?"), qsTr("This is the only complete copy of %1, and it's on this PC. Once it's deleted, Portal can't get the world back.").arg(world.name), label, run)
    }

    Connections {
        target: ShareFlow
        function onWorldRequested(id) { sheets.show(id) }
        function onNewWorldRequested(instanceId, world) { sheets.sheet(people).make(instanceId, world) }
        function onWorldActed(id, key) { sheets.act(id, key) }
    }
    Connections {
        target: SharedWorlds
        function onShowWanted(id) { sheets.show(id) }
        function onRestStopWanted(id) { sheets.stopRest(id) }
        function onDriveWanted(id) { sheets.sheet(drive).show(id) }
        function onPlaceWanted(id, options) { sheets.sheet(place).ask(id, options) }
        function onDiffers(id, scriptsOnly) {
            const world = SharedWorlds.world(id)
            const instance = world.instanceId ? Library.byId(world.instanceId) : null
            const pack = instance ? Sharing.packFor(instance) : null
            // An update of the shared pack brings mods and scripts together, so that comes first.
            if (pack && pack.role === "member" && pack.updateAvailable)
                ShareFlow.showUpdate(pack)
            else if (scriptsOnly)
                sheets.sheet(ask).ask(id, "scripts", null)
            else
                SharedWorlds.getMods(id)
        }
        function onTold(id, what, problem) {
            const taken = people.item !== null && people.item.heard(id, what, problem)
            if (what === "agree" && problem.length === 0) {
                sheets.placing = id
                sheets.placeNow()
            } else if (!taken && what === "share" && SharedWorlds.world(id).id !== undefined) {
                // Its window was closed meanwhile, or shows another world by now.
                const name = SharedWorlds.world(id).name
                if (problem.length === 0)
                    App.toast("success", qsTr("%1 is a world you keep going together now").arg(name))
                else
                    App.toast("error", qsTr("%1 wasn't shared").arg(name), problem)
            } else if (!taken && problem.length > 0) {
                App.toast("error", qsTr("That didn't work"), problem)
            }
        }
        function onChanged() { sheets.placeNow() }
    }
    Connections {
        target: Library
        function onWorldsAtStake(instanceId, name, worlds, forGood) {
            sheets.sheet(stake).ask(worlds.length === 1 ? qsTr("Delete %1 and the latest save of %2?").arg(name).arg(worlds[0]) : qsTr("Delete %1 and the latest save of %Ln worlds?", "", worlds.length).arg(name),
                                    qsTr("The latest save of %1 is only on this PC. If you delete it, your friends can only continue from an older one. It syncs while Portal is open here and one of them is online.").arg(worlds.join(", ")),
                                    qsTr("Delete anyway"), () => Library.removeAnyway(instanceId, forGood))
        }
    }
    function placeNow() {
        if (placing.length === 0)
            return
        const world = SharedWorlds.world(placing)
        if (world.id !== undefined && world.state === "offered")
            return
        const id = placing
        placing = ""
        if (world.id !== undefined && world.state === "noDrive")
            sheet(drive).show(id)
        else if (world.id !== undefined && world.state === "noPlace")
            SharedWorlds.play(id)
    }

    Loader {
        id: people
        active: false
        sourceComponent: SharedWorldDialog {
            onAskRequested: (id, kind, extra) => {
                close()
                sheets.sheet(ask).ask(id, kind, extra)
            }
        }
    }
    Loader {
        id: ask
        active: false
        sourceComponent: SharedWorldAsk {}
    }
    Loader {
        id: stake
        active: false
        sourceComponent: InstanceConfirm {
            objectName: "worldsAtStake"
        }
    }
    Loader {
        id: rest
        active: false
        sourceComponent: InstanceConfirm {
            objectName: "endedWorldAsk"
        }
    }
    Loader {
        id: drive
        active: false
        sourceComponent: DriveDialog {
            // Said yes to a world first: the question where it goes comes next.
            onConnected: id => {
                if (id.length > 0) {
                    sheets.placing = id
                    sheets.placeNow()
                }
            }
        }
    }
    Loader {
        id: driveLeave
        active: false
        sourceComponent: DriveLeaveDialog {}
    }
    Loader {
        id: place
        active: false
        sourceComponent: SharedWorldPlace {}
    }
}
