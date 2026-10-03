import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// One project: who made it, what it does, what installing it will do, and its
// pictures, versions and changelog. The header comes from what the search
// already knew, so the page opens at once and fills in behind it.
FocusScope {
    id: view

    required property Item host

    property string tab: "description"

    readonly property string projectId: host.projectId
    readonly property var hit: Discover.hit(projectId)
    readonly property bool ready: Discover.projectState === "ready" && Discover.project !== null && Discover.project.id === projectId
    readonly property var project: ready ? Discover.project : null
    readonly property bool failed: Discover.projectState === "error"
    readonly property int gutter: host.gutter
    readonly property bool narrow: width < 900
    readonly property real actionWidth: narrow ? 200 : 232
    readonly property var rollback: hit ? Discover.canRollback(hit.id) : ({ available: false })
    readonly property bool pack: hit !== null && hit.type === "modpack"

    readonly property var tabList: {
        const p = project
        const out = [{ key: "description", label: qsTr("Description"), icon: "file-text" }]
        if (!p || p.gallery.length > 0)
            out.push({ key: "gallery", label: qsTr("Gallery"), icon: "images", count: p ? p.gallery.length : undefined })
        out.push({ key: "versions", label: qsTr("Versions"), icon: "tag", count: p ? p.versions.length : undefined })
        out.push({ key: "changelog", label: qsTr("Changelog"), icon: "scroll-text" })
        return out
    }

    function load() {
        if (projectId === "")
            return
        tab = "description"
        Discover.openProject(projectId, host.contextId)
    }

    onProjectIdChanged: Qt.callLater(load)
    Component.onCompleted: Qt.callLater(load)
    onTabListChanged: {
        if (!tabList.some(t => t.key === tab))
            tab = "description"
    }

    Keys.onEscapePressed: host.backRequested()

    // For scripted runs of the lab.
    function lab(c) {
        if (c.op === "tab")
            tab = c.name
        else if (c.op === "lightbox" && project)
            lightbox.show(project.gallery, c.index || 0)
    }

    DiscoverCardState {
        id: card
        hit: view.hit
        contextId: view.host.contextId
    }

    // Back, and where this sits
    Row {
        x: view.gutter - 8
        y: 14
        height: 34
        spacing: 6

        Button {
            id: back
            objectName: "projectBack"
            variant: "ghost"
            iconName: "chevron-left"
            text: qsTr("Back")
            tip: qsTr("Back to the results")
            onClicked: view.host.backRequested()
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: view.host.typeLabel
            role: "meta"
            color: Theme.textDim
        }
    }

    DiscoverIcon {
        id: icon
        x: view.gutter
        y: 60
        size: 72
        source: view.hit ? view.hit.icon : ""
        name: view.hit ? view.hit.title : ""
    }

    Column {
        id: identity
        x: view.gutter + 92
        y: 56
        width: view.width - x - view.gutter - view.actionWidth - 24
        spacing: 6

        Label {
            width: parent.width
            text: view.hit ? view.hit.title : ""
            role: "display"
            font.pixelSize: view.narrow ? 26 : 30
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            lineHeight: 1.05
        }
        Row {
            spacing: 10
            height: 20

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: view.hit ? qsTr("by %1").arg(view.hit.author) : ""
                color: Theme.textMuted
            }
            DiscoverSourceMark {
                anchors.verticalCenter: parent.verticalCenter
                source: view.hit ? view.hit.source : ""
                alsoOn: view.hit ? view.hit.alsoOn : ""
                size: 14
                labelled: true
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: view.hit !== null && view.hit.loaders.length > 0
                textFormat: Text.StyledText
                role: "meta"
                color: Theme.textDim
                text: {
                    if (!view.hit)
                        return ""
                    return view.hit.loaders.map(l => "<font color=\"" + Theme.loaderColor(l) + "\">" + Discover.loaderLabel(l) + "</font>").join("&nbsp;&nbsp; ")
                }
            }
        }
        Row {
            id: stats
            spacing: 16
            height: 18

            Row {
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "download"; size: 13; color: Theme.textDim; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit ? Util.shortCount(view.hit.downloads) : ""; role: "small"; tabular: true; color: Theme.textMuted; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                visible: view.hit !== null && view.hit.follows >= 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "heart"; size: 13; color: Theme.textDim; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit && view.hit.follows >= 0 ? Util.shortCount(view.hit.follows) : ""; role: "small"; tabular: true; color: Theme.textMuted; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "history"; size: 13; color: Theme.textDim; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit ? qsTr("Updated %1").arg(Format.ago(view.hit.updated).toLowerCase()) : ""; role: "small"; color: Theme.textMuted; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                visible: view.pack && view.hit !== null && view.hit.modCount > 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "puzzle"; size: 13; color: Theme.textDim; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit ? Format.count(view.hit.modCount, qsTr("1 mod"), qsTr("%1 mods")) : ""; role: "small"; color: Theme.textMuted; anchors.verticalCenter: parent.verticalCenter }
            }
        }
    }

    // What installing does, and what else can be done with it
    Column {
        id: actions
        x: view.width - view.gutter - view.actionWidth
        y: 62
        width: view.actionWidth
        spacing: 8

        DiscoverAction {
            objectName: "projectAction"
            width: parent.width
            buttonWidth: parent.width
            card: card
            emphasized: true
            captionLines: 3
            onInstallRequested: anchor => view.host.install(view.hit, anchor)
        }
        Button {
            objectName: "projectOpenInstance"
            visible: view.pack && (card.kind === "installed" || card.kind === "update")
            width: parent.width
            iconName: "play"
            text: qsTr("Open instance")
            onClicked: view.host.openInstance(Library.byId(card.info.instanceId))
        }
        Button {
            objectName: "projectRollback"
            visible: view.pack && view.rollback.available && card.kind !== "working"
            width: parent.width
            variant: "ghost"
            iconName: "undo-2"
            text: qsTr("Roll back to %1").arg(view.rollback.version ? Util.versionLabel(view.rollback.version) : "")
            onClicked: view.host.openUpdate(view.hit, "", "rollback")
        }
    }

    readonly property real headBottom: Math.max(icon.y + icon.height, identity.y + identity.height, actions.y + actions.height) + 16

    Tabs {
        id: tabs
        objectName: "projectTabs"
        x: view.gutter
        y: view.headBottom
        width: view.width - view.gutter * 2
        tabs: view.tabList
        current: view.tab
        onPicked: key => {
            view.tab = key
            current = Qt.binding(() => view.tab)
        }
    }

    Loader {
        id: body
        x: 0
        y: tabs.y + tabs.height + 14
        width: view.width
        height: view.height - y
        asynchronous: true
        visible: !view.failed
        sourceComponent: view.tab === "gallery" ? galleryTab : view.tab === "versions" ? versionsTab : view.tab === "changelog" ? changelogTab : descriptionTab
    }

    Component {
        id: descriptionTab
        DiscoverDescription {
            hit: view.hit
            project: view.project
            gutter: view.gutter
            onImageClicked: url => lightbox.show([{ url: url, title: "", description: "" }], 0)
        }
    }
    Component {
        id: galleryTab
        DiscoverGallery {
            project: view.project
            gutter: view.gutter
            onOpened: (items, index) => lightbox.show(items, index)
        }
    }
    Component {
        id: versionsTab
        DiscoverVersions {
            host: view.host
            hit: view.hit
            project: view.project
            gutter: view.gutter
        }
    }
    Component {
        id: changelogTab
        DiscoverChangelog {
            project: view.project
            gutter: view.gutter
        }
    }

    EmptyState {
        x: 0
        y: tabs.y + tabs.height
        width: view.width
        height: Math.min(360, view.height - y)
        visible: view.failed
        iconName: Discover.projectError === "missing" ? "search-x" : "wifi-off"
        title: Discover.projectError === "missing" ? qsTr("This project is gone") : qsTr("Can't load this page")
        detail: Discover.projectError === "missing" ? qsTr("It may have been removed or renamed. Go back and search again.") : qsTr("Check your connection. The header above is what the search already knew.")

        Button {
            variant: "primary"
            visible: Discover.projectError !== "missing"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: view.load()
        }
        Button {
            text: qsTr("Back to the results")
            onClicked: view.host.backRequested()
        }
    }

    DiscoverLightbox {
        id: lightbox
    }
}
