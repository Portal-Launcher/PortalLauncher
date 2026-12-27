import QtQuick
import Portal
import Portal.Backend

// Under Google Drive: the shared worlds that ended and still lie there, for as long as they can be had back. Also after it
// was disconnected, as getting one back takes no sign-in. Its name and what it is found by stand in the page, where the
// search reads them.
SettingRow {
    id: row

    // Read by the search: a row that isn't on the page isn't found either.
    property string searchNeeds
    readonly property var worlds: SharedWorlds.drive.resting || []

    objectName: "endedWorldsRow"
    present: worlds.length > 0
    description: qsTr("When a shared world ends, your copy stays in Google Drive for 30 days.")
    leadWidth: 36
    iconName: "rotate-ccw"

    below: Column {
        width: parent ? parent.width : 0

        Repeater {
            // By number, so a row stays the same one while its progress moves.
            model: row.worlds.length

            EndedWorldRow {
                required property int index
                width: parent.width
                last: index === row.worlds.length - 1
                world: row.worlds[index] || ({})
                onDeleteAsked: ShareFlow.actOnWorld(world.id, "restDelete")
                onStopAsked: ShareFlow.actOnWorld(world.id, "restStop")
            }
        }
    }
}
