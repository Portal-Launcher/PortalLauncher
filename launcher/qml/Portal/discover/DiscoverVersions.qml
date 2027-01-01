import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords
import "DiscoverUtil.js" as Util

// The versions tab: every release of the project, newest first, with the one
// action that makes sense for each of them in the place you are installing to.
Item {
    id: versions

    required property Item host
    property var hit: null
    // The versions, which arrive on their own: the list, where it stands ("loading", "ready"
    // or "error"), the kind of failure, and whether it is every version ("all") or only the
    // ones the instance can run ("fit"), which is all a page for an instance asks for at first.
    property var all: []
    property string partState: "loading"
    property string problem: ""
    property string scope: "all"
    property int gutter: 28

    signal retryRequested()

    // Opens on releases when there are any: a page of alphas is not what most people came for.
    property string picked: ""
    readonly property bool hasReleases: all.some(v => v.channel === "release")
    readonly property string channel: picked !== "" ? picked : hasReleases ? "release" : "all"
    // Adding to an instance, the list starts with what that instance can run, as the
    // results did. When nothing fits, everything is shown so the page is not empty.
    property bool wantAll: false
    readonly property bool anyFit: all.some(v => v.compatible)
    readonly property bool fitsOnly: hasContext && !wantAll && anyFit
    readonly property bool ready: partState === "ready"
    // Every version is wanted and only the instance's are here: the rest are asked for.
    readonly property bool needAll: hit !== null && hasContext && ready && scope === "fit" && (wantAll || !anyFit)
    onNeedAllChanged: if (needAll) Discover.loadAllVersions(hit.id)
    Component.onCompleted: {
        if (needAll)
            Discover.loadAllVersions(hit.id)
        showLinked()
    }

    readonly property bool hasContext: host.context !== null
    readonly property var status: Discover.revision >= 0 && hit ? Discover.status(hit.id, hasContext ? host.contextId : "") : ({ state: "available" })
    readonly property int installedAt: all.findIndex(v => status.installedId ? v.id === status.installedId : status.installed && v.number === status.installed)
    readonly property var rows: all.filter(v => (channel === "all" || v.channel === channel) && (!fitsOnly || v.compatible))
    readonly property real rowWidth: Math.min(width - gutter * 2, 1000)
    readonly property bool github: hit !== null && hit.source === "github"

    // A link to one release, or to the pack in it, opens the list on that one.
    readonly property string linkedTag: github ? host.args.release || "" : ""
    readonly property string linkedFile: github ? host.args.file || "" : ""
    readonly property bool linked: linkedTag !== "" || linkedFile !== ""
    function isLinked(v) {
        return linked && (linkedTag === "" || v.number === linkedTag) && (linkedFile === "" || v.file === linkedFile)
    }
    // One release can hold the pack for Fabric and for NeoForge, and the one is no update for the other.
    readonly property var mineLoaders: github && installedAt >= 0 ? all[installedAt].loaders : []
    function otherLoader(v) {
        return mineLoaders.length > 0 && v.loaders.length > 0 && !v.loaders.some(l => mineLoaders.indexOf(l) >= 0)
    }
    readonly property int linkedAt: ready && linked ? all.findIndex(v => isLinked(v)) : -1
    readonly property bool linkedMissing: ready && linked && all.length > 0 && linkedAt < 0
    function showLinked() {
        if (linkedAt < 0)
            return
        if (!rows.some(v => isLinked(v)))
            picked = "all"
        Qt.callLater(() => list.positionViewAtIndex(rows.findIndex(v => isLinked(v)), ListView.Contain))
    }
    onLinkedAtChanged: showLinked()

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
                // The rest of the list is on its way.
                visible: versions.needAll
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Loading every version…")
                role: "small"
                color: Theme.textDim
            }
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
                enabled: versions.anyFit
                Accessible.name: qsTr("Only show versions that fit this instance")
                onClicked: {
                    versions.wantAll = !versions.wantAll
                    checked = Qt.binding(() => versions.fitsOnly)
                }
            }
        }
        Label {
            visible: !versions.hasContext && versions.ready
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("%Ln versions", "", versions.rows.length)
            role: "small"
            color: Theme.textDim
        }
    }

    DiscoverPartError {
        visible: versions.partState === "error"
        x: versions.gutter
        y: bar.height + 8
        title: qsTr("The versions could not be loaded.")
        problem: versions.problem
        said: versions.hit ? Discover.siteProblem(versions.hit.id, versions.problem) : ""
        onRetryRequested: versions.retryRequested()
    }

    Label {
        id: missingNote
        visible: versions.linkedMissing
        x: versions.gutter
        y: bar.height + 8
        width: versions.rowWidth
        text: versions.linkedFile === "" ? qsTr("The release %1 has no modpack in it. These do.").arg(versions.linkedTag)
            : qsTr("%1 is not there any more. These are.").arg(versions.linkedFile)
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        maximumLineCount: 2
    }

    // Waiting for the versions to arrive.
    Column {
        visible: versions.partState === "loading"
        x: versions.gutter
        y: bar.height + 4
        spacing: 8

        Repeater {
            model: versions.partState === "loading" ? 5 : 0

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
        y: bar.height + 4 + (missingNote.visible ? missingNote.height + 16 : 0)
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
            visible: versions.ready && list.count === 0 && !versions.needAll
            anchors.centerIn: parent
            iconName: "tag"
            readonly property bool none: versions.github && versions.all.length === 0
            title: !none ? qsTr("No versions match") : Discover.project && Discover.project.releases > 0 ? qsTr("No modpack in its releases") : qsTr("No releases yet")
            detail: none ? (Discover.project && Discover.project.releases > 0 ? qsTr("None of them has a .mrpack or a CurseForge pack in it.") : qsTr("Packs are installed from a repository's releases, and this one has none."))
                : versions.fitsOnly ? qsTr("None of the versions fit this instance. Turn the filter off to see all of them.") : qsTr("Nothing has been published on this channel.")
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
                        return current ? "installed" : newer && !versions.otherLoader(version) ? "update" : "none"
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
                    border.color: entry.current || versions.isLinked(entry.version) ? Theme.accentLine : rowHover.hovered ? Theme.lineStrong : Theme.line
                    opacity: entry.fits ? 1 : 0.6

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }
                }
                HoverHandler {
                    id: rowHover
                }

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, %2").arg(version.name).arg(InstanceWords.channel(version.channel))

                Label {
                    id: number
                    x: 18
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
                    x: parent.width - slot.width - 36 - width
                    // On one line with the button beside it.
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.version.channel === "release" && entry.index === 0 && (versions.channel === "all" || versions.channel === "release") ? qsTr("Latest")
                        : entry.version.channel === "release" ? qsTr("Release") : entry.version.channel === "beta" ? qsTr("Beta") : qsTr("Alpha")
                    role: "meta"
                    color: entry.channelColor
                }

                Label {
                    x: 18
                    y: 38
                    width: Math.max(0, tag.x - x - 12)
                    textFormat: Text.StyledText
                    role: "meta"
                    color: Theme.textDim
                    text: {
                        const v = entry.version
                        const here = entry.pack && Friends.packsRevision >= 0 ? Friends.inPack(versions.hit.id).filter(f => f.version === v.id) : []
                        const bits = here.length === 0 ? [] : ["<font color=\"" + Theme.accentText + "\">" + (here.length === 1 ? qsTr("%1 plays this one") : qsTr("%1 play this one")).arg(Util.plain(here.map(f => f.name).join(", "))) + "</font>"]
                        if (v.gameVersions.length > 0)
                            bits.push(Util.versionRange(v.gameVersions))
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
