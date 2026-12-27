import QtQuick
import Portal
import Portal.Backend
import ".."

// Projects one under the other, in two columns: a small picture and the words beside it, which is what somebody
// reads of a thing they have not heard of.
Item {
    id: list

    required property var section
    required property var front

    readonly property var items: section.items.slice(0, 6)
    readonly property int across: width >= 900 ? 2 : 1
    readonly property real gap: 10
    readonly property real rowHeight: 84

    function heightFor(w) {
        return 62 + Math.ceil(items.length / (w >= 900 ? 2 : 1)) * (rowHeight + gap) - gap
    }

    StoreHeading {
        width: parent.width
        title: list.section.title
        reason: list.section.reason
        more: list.section.more === true
        onMoreRequested: list.front.seeAll(list.section)
    }
    Grid {
        y: 62
        columns: list.across
        spacing: list.gap

        Repeater {
            model: list.items

            StoreItem {
                id: line
                required property var modelData
                width: Math.floor((list.width - (list.across - 1) * list.gap) / list.across)
                height: list.rowHeight
                entry: modelData
                actionItem: action
                flightTitle: title
                onOpened: list.front.opened(hit, line)
                onInstallRequested: anchor => list.front.installRequested(hit, anchor)
                onInstanceRequested: id => list.front.instanceRequested(id)
                scale: down ? Theme.pressScaleLarge : 1
                Behavior on scale {
                    NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: line.hot ? Theme.raised : Theme.surface
                    border.width: 1
                    border.color: line.hot ? Theme.lineStrong : Theme.line
                }
                StoreArt {
                    id: picture
                    x: 9
                    y: 9
                    width: 117
                    height: parent.height - 18
                    hit: line.hit
                    radius: Theme.radius
                    decodeSize: Qt.size(384, 216)
                }
                // On a scene of ours nothing says whose it is.
                DiscoverIcon {
                    visible: picture.own && line.hit !== null && (line.hit.icon || "") !== ""
                    anchors.centerIn: picture
                    size: 40
                    source: line.hit ? line.hit.icon : ""
                    name: line.hit ? line.hit.title : ""
                }
                Column {
                    x: picture.x + picture.width + 14
                    width: action.x - x - 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3

                    Label {
                        id: title
                        width: Math.min(implicitWidth, parent.width)
                        text: line.hit ? line.hit.title : ""
                        role: "title"
                    }
                    Label {
                        width: parent.width
                        text: line.hit ? line.hit.summary : ""
                        role: "small"
                        color: Theme.textMuted
                    }
                    Label {
                        visible: text !== ""
                        width: parent.width
                        text: line.why
                        role: "small"
                        color: Theme.text
                    }
                }
                StoreAction {
                    id: action
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    card: line.state_
                    hot: line.hot
                    size: "sm"
                    onActed: line.act()
                }
                FocusRing {
                    visible: line.activeFocus
                    ringRadius: Theme.radiusLg
                }
            }
        }
    }
}
