// SPDX-License-Identifier: GPL-3.0-only
import QtQuick
import Portal

// Everything a player's worlds count, by what it is about: travel, building, adventure. Each has a panel of its own, a
// line for every number, and under the word what that much is like. They stand beside each other while there is room.
Grid {
    id: life
    // [{ name, counts: [{ key, icon, number, label, like }] }]
    property var groups: []
    property int made: 0

    readonly property real each: Math.floor((width - (columns - 1) * columnSpacing) / columns)
    // One height for all of them in a row.
    readonly property real tall: {
        let most = 0
        for (let i = 0; made >= 0 && columns > 1 && i < repeater.count; i++) {
            const panel = repeater.itemAt(i)
            if (panel)
                most = Math.max(most, panel.need)
        }
        return most
    }

    columns: width >= 900 ? Math.max(1, Math.min(3, groups.length)) : 1
    columnSpacing: 16
    rowSpacing: 16

    Repeater {
        id: repeater
        model: life.groups
        onItemAdded: life.made++
        onItemRemoved: life.made++

        Rectangle {
            id: group
            required property var modelData
            readonly property real need: lines.implicitHeight + 34

            width: life.each
            height: Math.max(need, life.tall)
            radius: Theme.radiusLg
            color: Theme.surface
            border.width: 1
            border.color: Theme.line

            Column {
                id: lines
                x: 20
                y: 16
                width: parent.width - 40

                Label {
                    width: parent.width
                    height: 34
                    text: group.modelData.name
                    role: "heading"
                    font.pixelSize: 18
                    Accessible.role: Accessible.Heading
                }
                Repeater {
                    model: group.modelData.counts

                    Item {
                        id: one
                        required property var modelData
                        required property int index
                        objectName: "personCount-" + modelData.key
                        width: lines.width
                        height: words.height + 22

                        Accessible.role: Accessible.StaticText
                        Accessible.name: one.modelData.number + " " + one.modelData.label + (one.modelData.like ? ". " + one.modelData.like : "")

                        Rectangle {
                            visible: one.index > 0
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }
                        Icon {
                            id: sign
                            anchors.verticalCenter: parent.verticalCenter
                            name: one.modelData.icon
                            size: 18
                            color: Theme.textDim
                        }
                        Column {
                            id: words
                            x: 32
                            anchors.verticalCenter: parent.verticalCenter
                            width: number.x - x - 14
                            spacing: 1

                            Label {
                                width: parent.width
                                text: one.modelData.label
                                font.pixelSize: 14
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                            }
                            Label {
                                visible: text.length > 0
                                width: parent.width
                                text: one.modelData.like
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                            }
                        }
                        Label {
                            id: number
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: one.modelData.number
                            role: "hero"
                            font.capitalization: Font.MixedCase
                            font.pixelSize: 24
                            tabular: true
                        }
                    }
                }
            }
        }
    }
}
