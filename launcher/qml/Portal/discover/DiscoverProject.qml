import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// One project: who made it, what it does, what installing it will do, and its
// pictures, versions and changelog. The header comes from what the search
// already knew, so the page opens at once and fills in behind it. A project
// with a picture of its own opens on that picture, the way an instance opens on
// its cover.
FocusScope {
    id: view

    required property Item host

    property string tab: "description"

    readonly property string projectId: host.projectId
    // What a search already knew about it; a project opened from elsewhere
    // (an instance, a link) is known once its page has arrived.
    readonly property var known: Discover.projectState !== "" ? Discover.hit(projectId) : null
    readonly property var hit: known !== null ? known : project
    readonly property bool ready: Discover.projectState === "ready" && Discover.project !== null && Discover.project.id === projectId
    readonly property var project: ready ? Discover.project : null
    readonly property bool failed: Discover.projectState === "error"
    // Nothing to show a header for: the page could not be loaded at all.
    readonly property bool bare: failed && hit === null
    readonly property bool missing: Discover.projectError === "missing"
    readonly property int gutter: host.gutter
    readonly property bool narrow: width < 900
    readonly property real actionWidth: narrow ? 200 : 240
    readonly property var rollback: hit && Discover.revision >= 0 ? Discover.canRollback(hit.id) : ({ available: false })
    readonly property bool pack: hit !== null && hit.type === "modpack"
    readonly property bool art: hit !== null && hit.cover !== "" && !bare
    // What a modpack holds, when its site says.
    readonly property var contents: ready && pack && Discover.revision >= 0 ? Discover.packContents(hit.id, "") : ({ state: "none", count: 0 })
    // Plain values, so the tabs are only rebuilt when these really change.
    readonly property bool hasContents: contents.state !== "none"
    readonly property int contentsCount: contents.count

    // A tab the page does not offer (a CurseForge pack has no contents) shows the description.
    readonly property string shownTab: project === null || tabList.some(t => t.key === tab) ? tab : "description"

    readonly property var tabList: {
        const p = project
        const out = [{ key: "description", label: qsTr("Description"), icon: "file-text" }]
        if (hasContents)
            out.push({ key: "contents", label: qsTr("Contents"), icon: "boxes", count: contentsCount })
        if (!p || p.gallery.length > 0)
            out.push({ key: "gallery", label: qsTr("Gallery"), icon: "images", count: p ? p.gallery.length : undefined })
        out.push({ key: "versions", label: qsTr("Versions"), icon: "tag", count: p ? p.versions.length : undefined })
        out.push({ key: "changelog", label: qsTr("Changelog"), icon: "scroll-text" })
        // In a narrow window the facts beside the description get a tab of their own.
        if (narrow)
            out.push({ key: "details", label: qsTr("Details"), icon: "info" })
        return out
    }

    function load() {
        if (projectId === "")
            return
        Discover.openProject(projectId, host.contextId)
    }

    onProjectIdChanged: {
        tab = host.args.projectTab === "versions" ? "versions" : "description"
        Qt.callLater(load)
    }
    Component.onCompleted: {
        tab = host.args.projectTab === "versions" ? "versions" : "description"
        Qt.callLater(load)
    }
    // Which versions fit depends on the instance, so a change of instance asks again.
    readonly property string contextKey: host.args.packInstanceId || host.contextId
    onContextKeyChanged: {
        tab = host.args.projectTab === "versions" ? "versions" : "description"
        Qt.callLater(load)
    }
    onTabListChanged: {
        if (!tabList.some(t => t.key === tab) && project !== null)
            tab = "description"
    }

    Keys.onEscapePressed: host.backRequested()

    // For scripted runs of the lab.
    function lab(c) {
        if (c.op === "tab")
            tab = c.name
        else if (c.op === "lightbox" && project)
            lightbox.show(project.gallery, c.index || 0)
        else if (c.op === "focusBody" && body.item)
            body.item.forceActiveFocus(Qt.TabFocusReason)
    }

    DiscoverCardState {
        id: card
        hit: view.hit
        contextId: view.host.contextId
    }

    // Back, and where this sits
    Row {
        id: crumbs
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
            onClicked: view.host.backRequested()
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            // Which shelf this came from, as a word: it is a place, not a count.
            text: view.hit ? view.host.labelOf(view.hit.type) : ""
            role: "small"
            color: Theme.textDim
        }
    }

    // Where an install from this page goes, when the page was opened for one instance.
    Rectangle {
        id: target
        objectName: "projectContext"
        visible: view.host.context !== null && !view.bare
        anchors.right: parent.right
        anchors.rightMargin: view.gutter
        y: 13
        height: 36
        width: Math.min(pillRow.implicitWidth + 16, view.width - crumbs.x - crumbs.width - view.gutter - 20)
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.accentLine

        Accessible.role: Accessible.Grouping
        Accessible.name: view.host.context ? qsTr("Adding to %1, Minecraft %2, %3").arg(view.host.context.name).arg(view.host.context.mcVersion).arg(view.host.context.loader) : ""

        Row {
            id: pillRow
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 24
                height: 24
                radius: 6
                color: Theme.sunken

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    source: view.host.context ? view.host.context.icon : ""
                    sourceSize: Qt.size(48, 48)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Adding to")
                color: Theme.textMuted
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, Math.max(60, view.width * 0.3))
                text: view.host.context ? view.host.context.name : ""
                role: "strong"
                font.weight: Font.DemiBold
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: view.width > 760
                text: view.host.context ? view.host.context.mcVersion : ""
                role: "meta"
                color: Theme.textMuted
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: view.width > 760
                text: view.host.context ? view.host.context.loader : ""
                role: "meta"
                color: view.host.context ? Theme.loaderColor(view.host.context.loader) : Theme.textDim
            }
            IconButton {
                objectName: "projectContextLeave"
                anchors.verticalCenter: parent.verticalCenter
                extent: 28
                iconName: "x"
                iconSize: 14
                tip: qsTr("Stop adding to this instance")
                onClicked: view.host.leaveContext()
            }
        }
    }

    // Until the page has said who this is.
    Skeleton {
        visible: view.hit === null && !view.failed
        x: view.gutter
        y: 60
        width: 72
        height: 72
        radius: 18
    }
    Column {
        visible: view.hit === null && !view.failed
        x: view.gutter + 92
        y: 64
        spacing: 12

        Skeleton { width: 260; height: 28 }
        Skeleton { width: 180; height: 14 }
        Skeleton { width: 220; height: 14 }
    }

    // The project's own picture, carried the way the instance banner carries a cover.
    Item {
        id: banner
        objectName: "projectBanner"
        visible: view.art
        x: view.gutter
        y: 58
        width: view.width - view.gutter * 2
        height: view.art ? Math.round(Math.max(210, Math.min(300, width * 0.25))) : 0

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.obsidian
        }
        Cover {
            anchors.fill: parent
            source: view.art ? view.hit.cover : ""
            placeholder: Theme.obsidian
            decodeSize: Qt.size(1600, 900)
            scrim: 0.94
            // At full strength by the line the name stands on.
            scrimFrom: 0.12
            scrimTo: 0.82
            // Into the obsidian the banner stands on, not into flat black.
            scrimTone: Theme.obsidian
            fade: true
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: "transparent"
            border.width: 1
            border.color: Theme.line
        }
    }

    // Who it is: on the picture when there is one, beside the icon otherwise.
    readonly property real identityLeft: view.art ? banner.x + 20 + 64 + 18 : view.gutter + 92
    readonly property real identityBottom: view.art ? banner.y + banner.height - 20 : 0

    DiscoverIcon {
        id: icon
        visible: view.hit !== null
        x: view.art ? banner.x + 20 : view.gutter
        y: view.art ? view.identityBottom - size - 2 : 60
        size: view.art ? 64 : 72
        source: view.hit ? view.hit.icon : ""
        name: view.hit ? view.hit.title : ""
    }

    Column {
        id: identity
        visible: !view.bare
        x: view.identityLeft
        y: view.art ? view.identityBottom - height : 56
        width: view.width - x - view.gutter - view.actionWidth - (view.art ? 44 : 24)
        spacing: 6

        readonly property color ink: view.art ? Theme.onArt : Theme.text
        readonly property color inkSoft: view.art ? Theme.alpha(Theme.onArt, 0.78) : Theme.textMuted

        Label {
            width: parent.width
            text: view.hit ? view.hit.title : ""
            role: "display"
            font.pixelSize: view.art ? (view.narrow ? 30 : 42) : view.narrow ? 26 : 30
            color: identity.ink
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            lineHeight: 1.0
        }
        Row {
            spacing: 10
            height: 20

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: view.hit ? qsTr("by %1").arg(view.hit.author) : ""
                color: identity.inkSoft
            }
            DiscoverSourceMark {
                anchors.verticalCenter: parent.verticalCenter
                source: view.hit ? view.hit.source : ""
                alsoOn: view.hit ? view.hit.alsoOn : ""
                size: 14
                labelled: true
                labelColor: view.art ? identity.inkSoft : Theme.textDim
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
                    // On a picture the loaders take its ink, so they read on any art.
                    return view.hit.loaders.map(l => "<font color=\"" + (view.art ? identity.inkSoft : Theme.loaderColor(l)) + "\">" + Discover.loaderLabel(l) + "</font>").join("&nbsp;&nbsp; ")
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
                Icon { name: "download"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit ? Util.shortCount(view.hit.downloads) : ""; role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                visible: view.hit !== null && view.hit.follows >= 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "heart"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit && view.hit.follows >= 0 ? Util.shortCount(view.hit.follows) : ""; role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "history"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit ? qsTr("Updated %1").arg(Format.ago(view.hit.updated).toLowerCase()) : ""; role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                visible: view.contents.count > 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "boxes"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: Format.count(view.contents.count, qsTr("1 project inside"), qsTr("%1 projects inside")); role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
        }
    }

    // What installing does, and what else can be done with it
    Column {
        id: actions
        visible: view.hit !== null
        x: view.art ? banner.x + banner.width - 20 - view.actionWidth : view.width - view.gutter - view.actionWidth
        y: view.art ? view.identityBottom - height : 62
        width: view.actionWidth
        spacing: 8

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
            variant: view.art ? "secondary" : "ghost"
            iconName: "undo-2"
            text: qsTr("Back to %1").arg(view.rollback.version ? Util.versionLabel(view.rollback.version) : "")
            tip: qsTr("The version it had before its last update")
            onClicked: view.host.openUpdate(view.hit, "", "rollback")
        }
        DiscoverAction {
            objectName: "projectAction"
            width: parent.width
            buttonWidth: parent.width
            card: card
            emphasized: true
            captionLines: 3
            onArt: view.art
            onInstallRequested: anchor => view.host.install(view.hit, anchor)
        }
        // Kept for every instance, and the lists it is in.
        Row {
            width: parent.width
            spacing: 8

            FavoriteStar {
                id: projectStar
                objectName: "projectStar"
                width: parent.width - listsButton.width - 8
                labelled: true
                onArt: view.art
                hit: view.hit
            }
            Button {
                id: listsButton
                objectName: "projectLists"
                iconName: "list"
                trailingIconName: "chevron-down"
                tip: qsTr("Lists")
                onClicked: projectStar.openLists()
            }
        }
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier) && view.hit) {
            projectStar.toggle()
            event.accepted = true
        }
    }

    readonly property real headBottom: view.art ? banner.y + banner.height + 10
        : Math.max(icon.y + icon.height, identity.y + identity.height, actions.y + actions.height) + 16

    Tabs {
        id: tabs
        objectName: "projectTabs"
        visible: !view.bare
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
        sourceComponent: view.shownTab === "gallery" ? galleryTab : view.shownTab === "versions" ? versionsTab : view.shownTab === "changelog" ? changelogTab
            : view.shownTab === "contents" ? contentsTab : view.shownTab === "details" ? detailsTab : descriptionTab
    }

    Component {
        id: descriptionTab
        DiscoverDescription {
            hit: view.hit
            project: view.project
            gutter: view.gutter
            showSide: !view.narrow
            contextId: view.host.contextId
            onImageClicked: url => lightbox.show([{ url: url, title: "", description: "" }], 0)
            onProjectRequested: id => view.host.showProject(id)
        }
    }
    Component {
        id: contentsTab
        DiscoverContents {
            host: view.host
            hit: view.hit
            contents: view.contents
            gutter: view.gutter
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
    Component {
        id: detailsTab
        Flickable {
            id: details
            contentWidth: width
            contentHeight: facts.height + 40
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            SmoothWheel {
                flickable: details
            }

            DiscoverProjectSide {
                id: facts
                x: view.gutter
                y: 4
                width: Math.min(520, view.width - view.gutter * 2)
                hit: view.hit
                project: view.project
                contextId: view.host.contextId
                onProjectRequested: id => view.host.showProject(id)
            }
        }
    }

    // A project that is gone, or that could not be reached. With a header to
    // keep (a search knew it) this sits under it; without one it takes the page.
    EmptyState {
        id: failure
        objectName: "projectFailure"
        readonly property real lead: view.bare ? 56 : tabs.y + tabs.height
        readonly property real room: view.height - lead
        x: Math.round((view.width - width) / 2)
        y: lead
        width: room >= 400 ? view.width : room >= 300 ? 340 : 290
        height: Math.min(390, room)
        visible: view.failed
        iconName: view.missing ? "search-x" : "wifi-off"
        scene: Qt.resolvedUrl(view.missing ? "scene-noresults.png" : "scene-offline.png")
        title: view.missing ? qsTr("Project not found") : qsTr("Can't load this page")
        detail: view.missing ? qsTr("It may have been removed or renamed, or the link points to the wrong place.") : view.bare ? qsTr("Check your connection and try again.") : qsTr("Check your connection. The header above is what the search already knew.")

        Button {
            objectName: "projectRetry"
            variant: "primary"
            visible: !view.missing
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: view.load()
        }
        Button {
            objectName: "projectBrowse"
            variant: view.missing ? "primary" : "secondary"
            visible: view.missing && view.bare
            iconName: "compass"
            text: qsTr("Browse Discover")
            onClicked: view.host.browseInstead()
        }
        Button {
            objectName: "projectGoBack"
            text: qsTr("Back")
            onClicked: view.host.backRequested()
        }
    }

    DiscoverLightbox {
        id: lightbox
    }
}
