// SPDX-License-Identifier: GPL-3.0-only
import QtQuick
import Portal

// Everything a player's worlds count, a number and its word each: what was mined, walked, flown and so on.
Grid {
    id: grid
    property var counts: []

    // As many beside each other as the first times above them, so the two stand in line.
    columns: Math.max(2, Math.min(4, Math.floor((width + columnSpacing) / 186)))
    columnSpacing: 16
    rowSpacing: 16

    Repeater {
        model: grid.counts

        Column {
            id: one
            required property var modelData
            objectName: "personCount-" + modelData.key
            width: Math.floor((grid.width - (grid.columns - 1) * grid.columnSpacing) / grid.columns)
            spacing: 1

            Accessible.role: Accessible.StaticText
            Accessible.name: one.modelData.number + " " + one.modelData.label

            Label {
                width: parent.width
                text: one.modelData.number
                role: "heading"
                tabular: true
                elide: Text.ElideRight
            }
            Label {
                width: parent.width
                text: one.modelData.label
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
        }
    }
}
