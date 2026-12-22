import QtQuick
import Portal

// Collections: each a panel made of the pictures of what is in it.
Item {
    id: collections

    required property var section
    required property var front

    readonly property var items: section.items
    readonly property real gap: 14
    readonly property int across: Math.min(items.length, width >= 900 ? 3 : width >= 560 ? 2 : 1)

    function heightFor(w) {
        return 62 + 268
    }

    StoreHeading {
        width: parent.width
        title: collections.section.title
        reason: collections.section.reason
        more: collections.section.more === true
        onMoreRequested: collections.front.seeAll(collections.section)
    }
    Row {
        y: 62
        spacing: collections.gap

        Repeater {
            model: collections.items.slice(0, collections.across)

            Item {
                id: panel

                required property var modelData
                readonly property var shown: modelData.items.slice(0, 3)
                readonly property bool hot: near.hovered || activeFocus
                readonly property bool storeStop: true
                readonly property color ink: shown.length > 0 && shown[0].hit.ink ? shown[0].hit.ink : Theme.inkPale

                width: (collections.width - (collections.across - 1) * collections.gap) / collections.across
                height: 268
                activeFocusOnTab: true

                Accessible.role: Accessible.Button
                Accessible.name: modelData.title
                Accessible.description: modelData.text
                Accessible.onPressAction: collections.front.collectionOpened(modelData)
                Keys.onReturnPressed: collections.front.collectionOpened(modelData)
                Keys.onEnterPressed: collections.front.collectionOpened(modelData)
                Keys.onSpacePressed: collections.front.collectionOpened(modelData)

                HoverHandler {
                    id: near
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: collections.front.collectionOpened(panel.modelData)
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: panel.hot ? Theme.raised : Theme.surface
                    border.width: 1
                    border.color: panel.hot ? Theme.lineStrong : Theme.line

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }
                }
                // One large and two small, tight together like a contact sheet.
                Item {
                    id: sheet
                    x: 10
                    y: 10
                    width: parent.width - 20
                    height: 150
                    readonly property real big: Math.round((width - 6) * 0.64)

                    Repeater {
                        model: panel.shown

                        StoreArt {
                            required property var modelData
                            required property int index
                            hit: modelData.hit
                            hot: panel.hot
                            radius: Theme.radiusSm
                            x: index === 0 ? 0 : sheet.big + 6
                            y: index === 2 ? (sheet.height + 6) / 2 : 0
                            width: index === 0 ? sheet.big : sheet.width - sheet.big - 6
                            height: index === 0 ? sheet.height : (sheet.height - 6) / 2
                            decodeSize: index === 0 ? Qt.size(640, 360) : Qt.size(384, 216)
                        }
                    }
                }
                Label {
                    x: 18
                    y: 174
                    width: parent.width - 36
                    text: panel.modelData.title
                    role: "display"
                    font.pixelSize: 22
                }
                Label {
                    x: 18
                    y: 208
                    width: parent.width - 36
                    text: panel.modelData.text
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    lineHeight: 1.2
                }
                Label {
                    x: 18
                    y: 246
                    width: parent.width - 36
                    text: panel.modelData.count === 1 ? qsTr("1 project") : qsTr("%1 projects").arg(panel.modelData.count)
                    role: "small"
                    color: Theme.textDim
                }
                FocusRing {
                    visible: panel.activeFocus
                    ringRadius: Theme.radiusLg
                }
            }
        }
    }
}
