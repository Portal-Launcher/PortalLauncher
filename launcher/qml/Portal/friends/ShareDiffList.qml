import QtQuick
import Portal
import "Social.js" as Social

// What an update changes: mods added, updated and removed. The same list is
// shown to the owner before pushing and to members before applying.
// diff: { added: [{ name, version, source, size }], updated: [{ name, from, to }], removed: [{ name, version }] }
Column {
    id: diff

    property var changes: null
    // Members are told which files they will be asked about; owners which are uploaded.
    property bool memberSide: false

    readonly property var lines: {
        const out = []
        if (!changes)
            return out
        for (const a of changes.added)
            out.push({ kind: "added", name: a.name, detail: a.version, upload: a.source === "upload", size: a.size || 0 })
        for (const u of changes.updated)
            out.push({ kind: "updated", name: u.name, detail: u.from + "  →  " + u.to, upload: false, size: 0 })
        for (const r of changes.removed)
            out.push({ kind: "removed", name: r.name, detail: r.version, upload: false, size: 0 })
        return out
    }

    spacing: 0

    Repeater {
        model: diff.lines

        Item {
            id: line

            required property var modelData
            required property int index
            readonly property color tone: modelData.kind === "added" ? Theme.positive : modelData.kind === "removed" ? Theme.danger : Theme.info

            width: diff.width
            height: 34

            Accessible.role: Accessible.ListItem
            Accessible.name: (modelData.kind === "added" ? qsTr("Added %1") : modelData.kind === "removed" ? qsTr("Removed %1") : qsTr("Updated %1")).arg(modelData.name)

            Rectangle {
                visible: line.index > 0
                x: 12
                width: parent.width - 24
                height: 1
                color: Theme.line
            }
            Rectangle {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 20
                height: 20
                radius: 6
                color: Theme.alpha(line.tone, 0.14)

                Icon {
                    anchors.centerIn: parent
                    name: line.modelData.kind === "added" ? "plus" : line.modelData.kind === "removed" ? "minus" : "arrow-up"
                    size: 12
                    color: line.tone
                }
            }
            Label {
                id: nameLabel
                x: 42
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width - 42 - 12 - detailLabel.implicitWidth - 10 - (uploadTag.visible ? uploadTag.width + 10 : 0))
                text: line.modelData.name
                role: "strong"
                color: line.modelData.kind === "removed" ? Theme.textMuted : Theme.text
            }
            Label {
                id: detailLabel
                anchors.left: nameLabel.right
                anchors.leftMargin: 10
                anchors.baseline: nameLabel.baseline
                text: line.modelData.detail
                role: "meta"
                color: Theme.textDim
            }
            Rectangle {
                id: uploadTag
                visible: line.modelData.upload
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: tagRow.implicitWidth + 14
                height: 20
                radius: 6
                color: Theme.alpha(Theme.warning, 0.12)

                Row {
                    id: tagRow
                    anchors.centerIn: parent
                    spacing: 5

                    Icon {
                        name: "upload"
                        size: 11
                        color: Theme.warning
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: (diff.memberSide ? qsTr("Not from Modrinth") : qsTr("Uploaded")) + (line.modelData.size > 0 ? ", " + Social.bytes(line.modelData.size) : "")
                        role: "caption"
                        color: Theme.warning
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }
    }
}
