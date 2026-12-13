import QtQuick
import Portal
import Portal.Backend

// A list someone saved as a file: what it holds, asked about before anything is
// added. Projects the sites no longer have are found out right after and can be
// taken out from the Favorites place in one go.
Dialog {
    id: dialog

    property var read: ({})
    property bool asList: true

    objectName: "favoritesImportDialog"
    title: read.ok ? (read.name !== "" ? qsTr("Add \"%1\" to Favorites?").arg(read.name) : qsTr("Add these to Favorites?")) : qsTr("This file can't be opened")
    width: Math.min(520, parent ? parent.width - 48 : 520)

    function show(result) {
        read = result
        asList = true
        open()
    }

    Label {
        width: parent.width
        wrapMode: Text.WordWrap
        text: {
            const r = dialog.read
            if (!r.ok)
                return r.error === "notList" ? qsTr("%1 is not a list of favorites saved by Portal.").arg(r.file || "") : qsTr("%1 could not be read.").arg(r.file || "")
            const parts = [r.count === 1 ? qsTr("1 project from %1.").arg(r.file) : qsTr("%1 projects from %2.").arg(r.count).arg(r.file)]
            if (r.already > 0)
                parts.push(r.already === r.count ? qsTr("You have all of them already.") : r.already === 1 ? qsTr("1 you have already.") : qsTr("%1 you have already.").arg(r.already))
            if (r.skipped > 0)
                parts.push(r.skipped === 1 ? qsTr("1 entry names nothing that can be found and is left out.") : qsTr("%1 entries name nothing that can be found and are left out.").arg(r.skipped))
            return parts.join(" ")
        }
        color: Theme.textMuted
    }
    Label {
        visible: dialog.read.ok === true
        width: parent.width
        wrapMode: Text.WordWrap
        maximumLineCount: 3
        text: (dialog.read.titles || []).join(", ") + (dialog.read.count > (dialog.read.titles || []).length ? qsTr(" and %1 more").arg(dialog.read.count - dialog.read.titles.length) : "")
        role: "small"
    }
    CheckBox {
        visible: dialog.read.ok === true && dialog.read.name !== ""
        width: parent.width
        text: dialog.read.listExists ? qsTr("Put them in your list %1 too").arg(dialog.read.name) : qsTr("Keep them together as the list %1").arg(dialog.read.name)
        checked: dialog.asList
        onClicked: dialog.asList = checked
    }
    Label {
        visible: dialog.read.ok === true
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Each one is looked up on Modrinth and CurseForge once added. Nothing is installed.")
        role: "small"
        color: Theme.textDim
    }

    actions: [
        Button {
            text: dialog.read.ok ? qsTr("Cancel") : qsTr("Close")
            variant: "ghost"
            onClicked: dialog.close()
        },
        Button {
            objectName: "favoritesImportGo"
            visible: dialog.read.ok === true
            variant: "primary"
            iconName: "star"
            enabled: dialog.read.fresh > 0 || (dialog.asList && dialog.read.name !== "")
            text: dialog.read.fresh > 0 ? (dialog.read.fresh === 1 ? qsTr("Add 1") : qsTr("Add %1").arg(dialog.read.fresh)) : qsTr("Make the list")
            onClicked: {
                Favorites.confirmImport(dialog.asList)
                dialog.close()
            }
        }
    ]
}
