import QtQuick
import Portal
import Portal.Backend

// What Discover shows before anything is searched: featured modpacks with
// their cover art, then shelves picked from what is popular, what just
// updated, and what fits the instances you actually play.
Flickable {
    id: front

    property string type: "modpack"
    property real rightGutter: 28

    signal opened(var hit)
    signal installRequested(var hit, Item anchor)
    signal instanceRequested(string instanceId)
    signal seeAll(var section)

    readonly property var shelves: Discover.front
    readonly property bool loading: Discover.frontState === "loading" || Discover.frontState === "idle"
    readonly property real usable: width - rightGutter
    readonly property int columns: usable >= 960 ? 3 : usable >= 540 ? 2 : 1
    readonly property real cardWidth: Math.floor((usable - (columns - 1) * 12) / columns)
    readonly property real featureWidth: Math.round(Math.max(300, Math.min(480, (usable - 16) / 1.62)))
    readonly property real featureHeight: Math.round(featureWidth * 9 / 16)
    readonly property bool hasFeatured: type === "modpack"

    function focusFirst() {
        if (rail.count > 0 && hasFeatured)
            rail.itemAtIndex(0).forceActiveFocus()
        else
            nextItemInFocusChain(true).forceActiveFocus()
    }

    contentHeight: column.height + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    SmoothWheel {
        flickable: front
    }

    ScrollBar.vertical: ScrollBar {}

    Column {
        id: column
        width: front.usable
        spacing: 30

        // Featured modpacks
        Column {
            visible: front.hasFeatured && Discover.frontState !== "error"
            width: parent.width
            spacing: 12

            Item {
                width: parent.width
                height: 34

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Featured modpacks")
                    role: "heading"
                }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    IconButton {
                        iconName: "chevron-left"
                        tip: qsTr("Previous")
                        enabled: rail.contentX > 1
                        onClicked: rail.slide(-1)
                    }
                    IconButton {
                        iconName: "chevron-right"
                        tip: qsTr("Next")
                        enabled: rail.contentX < rail.contentWidth - rail.width - 1
                        onClicked: rail.slide(1)
                    }
                }
            }

            ListView {
                id: rail
                objectName: "discoverFeatured"
                width: parent.width
                height: front.featureHeight
                orientation: ListView.Horizontal
                spacing: 16
                clip: true
                interactive: false
                visible: !front.loading
                model: front.shelves.featured

                function slide(by) {
                    const step = front.featureWidth + spacing
                    const at = Math.round(contentX / step) + by
                    glide.to = Math.max(0, Math.min(contentWidth - width, at * step))
                    glide.restart()
                }

                NumberAnimation {
                    id: glide
                    target: rail
                    property: "contentX"
                    duration: Theme.slow
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.emphasized
                }

                delegate: DiscoverFeatureCard {
                    required property var modelData
                    required property int index
                    width: front.featureWidth
                    height: front.featureHeight
                    hit: modelData
                    onOpened: front.opened(modelData)
                    onInstallRequested: anchor => front.installRequested(modelData, anchor)
                    onInstanceRequested: id => front.instanceRequested(id)
                    onActiveFocusChanged: if (activeFocus) rail.positionViewAtIndex(index, ListView.Contain)
                    Keys.onRightPressed: if (index < rail.count - 1) rail.itemAtIndex(index + 1).forceActiveFocus()
                    Keys.onLeftPressed: if (index > 0) rail.itemAtIndex(index - 1).forceActiveFocus()
                }
            }
            Row {
                visible: front.loading
                height: front.featureHeight
                spacing: 16

                Repeater {
                    model: 2
                    Skeleton {
                        width: front.featureWidth
                        height: front.featureHeight
                        radius: Theme.radiusLg
                    }
                }
            }
        }

        // Shelves
        Repeater {
            model: front.loading ? [] : front.shelves.sections

            Column {
                id: shelf

                required property var modelData

                width: column.width
                spacing: 12

                Item {
                    width: parent.width
                    height: 34

                    Label {
                        id: shelfTitle
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - more.width - 16)
                        text: shelf.modelData.title
                        role: "heading"
                    }
                    Label {
                        anchors.left: shelfTitle.right
                        anchors.leftMargin: 12
                        anchors.baseline: shelfTitle.baseline
                        width: Math.max(0, parent.width - shelfTitle.width - more.width - 28)
                        text: shelf.modelData.note
                        role: "small"
                        color: Theme.textDim
                    }
                    Button {
                        id: more
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        variant: "ghost"
                        text: qsTr("See all")
                        trailingIconName: "arrow-right"
                        Accessible.name: qsTr("See all: %1").arg(shelf.modelData.title)
                        onClicked: front.seeAll(shelf.modelData)
                    }
                }

                Grid {
                    columns: front.columns
                    spacing: 12

                    Repeater {
                        model: shelf.modelData.items

                        DiscoverPickCard {
                            required property var modelData
                            width: front.cardWidth
                            hit: modelData
                            stat: shelf.modelData.key === "popular" ? "weekly" : shelf.modelData.key === "updated" ? "updated" : "downloads"
                            onOpened: front.opened(modelData)
                            onInstallRequested: anchor => front.installRequested(modelData, anchor)
                            onInstanceRequested: id => front.instanceRequested(id)
                        }
                    }
                }
            }
        }

        // Loading shelves
        Repeater {
            model: front.loading ? 2 : 0

            Column {
                width: column.width
                spacing: 12

                Skeleton {
                    width: 220
                    height: 22
                }
                Grid {
                    columns: front.columns
                    spacing: 12

                    Repeater {
                        model: front.columns * 2
                        Skeleton {
                            width: front.cardWidth
                            height: 84
                            radius: Theme.radiusLg
                        }
                    }
                }
            }
        }
    }
}
