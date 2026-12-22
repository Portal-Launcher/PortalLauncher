import QtQuick
import Portal
import Portal.Backend
import ".."
import "../../Format.js" as Format

// What the creators you follow have released, one line for each of them.
Item {
    id: releases

    required property var section
    required property var front

    readonly property var items: section.items.slice(0, 6)
    readonly property int across: width >= 900 ? 2 : 1

    function heightFor(w) {
        return 62 + Math.ceil(items.length / (w >= 900 ? 2 : 1)) * 82 - 10
    }

    StoreHeading {
        width: parent.width
        title: releases.section.title
        reason: releases.section.reason
        more: true
        onMoreRequested: releases.front.creatorsOpened()
    }
    Grid {
        y: 62
        columns: releases.across
        spacing: 10

        Repeater {
            model: releases.items

            StoreItem {
                id: line
                required property var modelData
                width: (releases.width - (releases.across - 1) * 10) / releases.across
                height: 72
                entry: modelData
                actionItem: action
                flightIcon: icon
                flightTitle: title
                onOpened: releases.front.opened(hit, line)
                onInstallRequested: anchor => releases.front.installRequested(hit, anchor)
                onInstanceRequested: id => releases.front.instanceRequested(id)

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: line.hot ? Theme.raised : Theme.surface
                    border.width: 1
                    border.color: line.hot ? Theme.lineStrong : Theme.line
                }
                DiscoverIcon {
                    id: icon
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    size: 48
                    source: line.hit ? line.hit.icon : ""
                    name: line.hit ? line.hit.title : ""
                }
                Column {
                    x: 74
                    width: action.x - x - 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Label {
                        id: title
                        width: parent.width
                        text: line.hit ? line.hit.title : ""
                        role: "title"
                    }
                    Label {
                        width: parent.width
                        text: line.why
                        role: "small"
                        color: Theme.textMuted
                    }
                }
                StoreAction {
                    id: action
                    anchors.right: parent.right
                    anchors.rightMargin: 12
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
