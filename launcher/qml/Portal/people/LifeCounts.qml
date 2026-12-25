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
                rowSpacing: 22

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
                        Item {
                            width: parent.width
                            height: word.height

                            Label {
                                id: word
                                width: parent.width
                                text: one.modelData.label
                                color: Theme.textMuted
                                elide: Text.ElideRight
                                opacity: 1 - like.opacity
                            }
                            // A second line of it lies over the space between the rows, so nothing moves.
                            Label {
                                id: like
                                width: parent.width
                                text: one.modelData.like
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                                opacity: over.hovered && text.length > 0 ? 1 : 0
                                visible: opacity > 0
                                Behavior on opacity { NumberAnimation { duration: Theme.fast } }
                            }
                        }
                    }
                }
            }
        }
    }
}
