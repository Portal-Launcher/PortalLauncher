import QtQuick
import Portal
import Portal.Backend
import "../instance"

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

    Connections {
        target: ShareFlow
        function onWorldRequested(id) { sheets.show(id) }
        function onNewWorldRequested(instanceId, world) { sheets.sheet(people).make(instanceId, world) }
        function onWorldActed(id, key) { sheets.act(id, key) }
    }
    Connections {
        target: SharedWorlds
        function onShowWanted(id) { sheets.show(id) }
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
            sheets.sheet(stake).ask(worlds.length === 1 ? qsTr("Delete %1 with the last evening in %2?").arg(name).arg(worlds[0]) : qsTr("Delete %1 with the last evening in %Ln worlds?", "", worlds.length).arg(name),
                                    qsTr("The newest evening in %1 is only on this PC. Once it's gone, your friends can only go on from an older one. It reaches them by itself while Portal is open here and one of them is online.").arg(worlds.join(", ")),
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
