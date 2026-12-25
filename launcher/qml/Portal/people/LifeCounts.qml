// SPDX-License-Identifier: GPL-3.0-only
import QtQuick
import Portal

// Everything a player's worlds count, a number and its word each, by what it is about: travel, building, adventure.
// Pointing at one says what that much is like.
Column {
    id: life
    // [{ name, counts: [{ key, number, label, like }] }]
    property var groups: []

    spacing: 26

    Repeater {
        model: life.groups

        Column {
            id: group
            required property var modelData
            width: life.width
            spacing: 10

            Label {
                text: group.modelData.name
                role: "title"
            }
            Grid {
                id: grid
                width: parent.width
                // As many beside each other as the first times on the page.
                columns: Math.max(2, Math.min(4, Math.floor((width + columnSpacing) / 186)))
                columnSpacing: 16
                rowSpacing: 20

                Repeater {
                    model: group.modelData.counts

                    Column {
                        id: one
                        required property var modelData
                        objectName: "personCount-" + modelData.key
                        width: Math.floor((grid.width - (grid.columns - 1) * grid.columnSpacing) / grid.columns)
                        spacing: 2

                        Accessible.role: Accessible.StaticText
                        Accessible.name: one.modelData.number + " " + one.modelData.label + (one.modelData.like ? ". " + one.modelData.like : "")

                        HoverHandler { id: over }

                        Label {
                            width: parent.width
                            text: one.modelData.number
                            role: "hero"
                            font.capitalization: Font.MixedCase
                            font.pixelSize: 30
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 18
                            tabular: true
                        }
                        Label {
                            width: parent.width
                            text: over.hovered && one.modelData.like ? one.modelData.like : one.modelData.label
                            color: over.hovered && one.modelData.like ? Theme.text : Theme.textMuted
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
}
