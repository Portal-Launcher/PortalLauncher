import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// The versions tab: every release of the project, newest first, with the one
// action that makes sense for each of them in the place you are installing to.
Item {
    id: versions

    required property Item host
    property var hit: null
    property var project: null
    property int gutter: 28
    // Opens on releases when there are any: a page of alphas is not what most people came for.
    property string picked: ""
    readonly property bool hasReleases: all.some(v => v.channel === "release")
    readonly property string channel: picked !== "" ? picked : hasReleases ? "release" : "all"
    // Adding to an instance, the list starts with what that instance can run, as the
    // results did. When nothing fits, everything is shown so the page is not empty.
    property bool fitsOnly: hasContext && all.some(v => v.compatible)

    readonly property bool hasContext: host.context !== null
    readonly property var status: Discover.revision >= 0 && hit ? Discover.status(hit.id, hasContext ? host.contextId : "") : ({ state: "available" })
    readonly property var all: project ? project.versions : []
    readonly property int installedAt: all.findIndex(v => status.installedId ? v.id === status.installedId : status.installed && v.number === status.installed)
    readonly property var rows: all.filter(v => (channel === "all" || v.channel === channel) && (!fitsOnly || v.compatible))
    readonly property real rowWidth: Math.min(width - gutter * 2, 1000)

    Item {
        id: bar
        x: gutter
        width: versions.rowWidth
        height: 44

        Segmented {
            id: channels
            objectName: "versionChannels"
            anchors.verticalCenter: parent.verticalCenter
            value: versions.channel
            options: [
                { value: "all", label: qsTr("All") },
                { value: "release", label: qsTr("Release") },
                { value: "beta", label: qsTr("Beta") },
                { value: "alpha", label: qsTr("Alpha") }
            ]
            onPicked: v => {
                versions.picked = v
                value = Qt.binding(() => versions.channel)
            }
        }
        Row {
            visible: versions.hasContext
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: versions.host.context ? qsTr("Only what fits %1").arg(versions.host.context.name) : ""
                role: "small"
                color: Theme.textMuted
            }
            Switch {
                objectName: "versionFits"
                anchors.verticalCenter: parent.verticalCenter
                checked: versions.fitsOnly
                Accessible.name: qsTr("Only show versions that fit this instance")
                onClicked: {
                    versions.fitsOnly = !versions.fitsOnly
                    checked = Qt.binding(() => versions.fitsOnly)
                }
            }
        }
        Label {
            visible: !versions.hasContext && versions.project !== null
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: Format.count(versions.rows.length, qsTr("1 version"), qsTr("%1 versions"))
            role: "small"
            color: Theme.textDim
        }
    }

    // Waiting for the page to arrive.
    Column {
        visible: versions.project === null
        x: versions.gutter
        y: bar.height + 4
        spacing: 8

        Repeater {
            model: versions.project === null ? 5 : 0

            Skeleton {
                width: versions.rowWidth
                height: 68
                radius: Theme.radiusLg
            }
        }
    }

    ListView {
        id: list
        objectName: "versionList"
        y: bar.height + 4
        width: parent.width
        height: parent.height - y
        clip: true
        model: versions.rows
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        bottomMargin: 40
        cacheBuffer: 400
        spacing: 8

        SmoothWheel {
            flickable: list
        }

        DiscoverFocusScroll {
            view: list
        }

        ScrollBar.vertical: ScrollBar {}

        EmptyState {
            visible: versions.project !== null && list.count === 0
            anchors.centerIn: parent
            iconName: "tag"
            title: qsTr("No versions match")
            detail: versions.fitsOnly ? qsTr("None of the versions fit this instance. Turn the filter off to see all of them.") : qsTr("Nothing has been published on this channel.")
        }

        delegate: Item {
            id: entry

            required property var modelData
            required property int index

            readonly property var version: modelData
            readonly property bool pack: versions.hit !== null && versions.hit.type === "modpack"
            readonly property bool current: versions.status.installedId ? version.id === versions.status.installedId : versions.status.installed !== undefined && version.number === versions.status.installed
            readonly property int versionPosition: versions.all.findIndex(v => v.id === version.id)
            readonly property bool newer: versions.installedAt >= 0 ? versionPosition >= 0 && versionPosition < versions.installedAt
                : versions.status.state === "update" && version.id === versions.status.latestId
            readonly property bool fits: pack || !versions.hasContext || version.compatible
            readonly property color channelColor: version.channel === "release" ? Theme.positive : version.channel === "beta" ? Theme.warning : Theme.danger
            // install, update, pick, installed, none, nofit
            readonly property string verb: {
                if (pack) {
                    if (versions.status.state === "installed" || versions.status.state === "update")
                        return current ? "installed" : newer ? "update" : "none"
                    return "install"
                }
                if (versions.hasContext)
                    return !fits ? "nofit" : current ? "installed" : "install"
                return "pick"
            }

            width: list.width
            height: 68

            Item {
                id: card
                x: versions.gutter
                width: versions.rowWidth
                height: 68

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: rowHover.hovered ? Theme.raised : Theme.surface
                    border.width: 1
                    border.color: entry.current ? Theme.accentLine : rowHover.hovered ? Theme.lineStrong : Theme.line
                    opacity: entry.fits ? 1 : 0.6

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }
                }
                HoverHandler {
                    id: rowHover
                }

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, %2").arg(version.name).arg(version.channel)

                Rectangle {
                    x: 16
                    y: 18
                    width: 8
                    height: 8
                    radius: 4
                    color: entry.channelColor
                }
                Label {
                    id: number
                    x: 34
                    y: 12
                    width: Math.min(implicitWidth, 240)
                    text: entry.version.number
                    role: "title"
                }
                Label {
                    anchors.left: number.right
                    anchors.leftMargin: 10
                    anchors.baseline: number.baseline
                    width: Math.max(0, tag.x - x - 12)
                    text: entry.version.name
                    role: "small"
                    color: Theme.textDim
                }
                Label {
                    id: tag
                    x: parent.width - slot.width - 32 - width
                    anchors.baseline: number.baseline
                    text: entry.version.channel === "release" && entry.index === 0 && (versions.channel === "all" || versions.channel === "release") ? qsTr("Latest") : entry.version.channel
                    role: "meta"
                    color: entry.channelColor
                }

                Label {
                    x: 34
                    y: 38
                    width: parent.width - x - slot.width - 40
                    textFormat: Text.StyledText
                    role: "meta"
                    color: Theme.textDim
                    text: {
                        const v = entry.version
                        const bits = [Util.versionRange(v.gameVersions)]
                        for (const l of v.loaders)
                            bits.push("<font color=\"" + Theme.loaderColor(l) + "\">" + Discover.loaderLabel(l) + "</font>")
                        bits.push(Format.ago(v.published))
                        bits.push(qsTr("%1 downloads").arg(Util.shortCount(v.downloads)))
                        bits.push(Util.fileSize(v.size))
                        return bits.join("&nbsp;&nbsp; ")
                    }
                }

                Item {
                    id: slot
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(button.visible ? button.width : 0, statement.visible ? statement.width : 0)
                    height: 34

                    Button {
                        id: button
                        objectName: "versionAction" + entry.index
                        visible: entry.verb === "install" || entry.verb === "update" || entry.verb === "pick"
                        anchors.right: parent.right
                        variant: "secondary"
                        focusPolicy: Qt.StrongFocus
                        iconName: entry.verb === "update" ? "arrow-up" : entry.verb === "pick" ? "plus" : "download"
                        text: entry.verb === "update" ? qsTr("Update to this") : entry.verb === "pick" ? qsTr("Add to instance") : qsTr("Install")
                        onClicked: versions.host.installVersion(versions.hit, entry.version.id, button)
                    }
                    Row {
                        id: statement
                        visible: entry.verb === "installed" || entry.verb === "nofit"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7

                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: entry.verb === "installed" ? "circle-check" : "circle-slash"
                            size: 15
                            color: entry.verb === "installed" ? Theme.positive : Theme.textDim
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: entry.verb === "installed" ? qsTr("Installed") : qsTr("Doesn't fit")
                            role: "strong"
                            color: entry.verb === "installed" ? Theme.text : Theme.textMuted
                        }
                    }
                }
            }
        }
    }
}
