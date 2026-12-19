import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// One project, as the sheet that rises over the results: who made it, what it
// does, what installing it will do, and its pictures, versions and changelog.
// The sheet is made once and kept; opening a project hands it a new id. The
// header comes from what the search already knew, so it is never empty, and
// each part of the page (description, versions, who made it) fills in as its
// own request answers, with its own placeholder and its own failure.
FocusScope {
    id: view

    required property Item host

    property string tab: "description"

    // The project on the sheet. It stays while the sheet goes down, so nothing empties on the way.
    property string projectId: ""
    // Where each part stands, as the backend says it for the project that is open there.
    readonly property var parts: Discover.projectParts
    readonly property bool mine: projectId !== "" && parts.id === projectId
    // What a search already knew about it; a project opened from elsewhere
    // (an instance, a link) is known once its page has arrived.
    readonly property var known: projectId !== "" && Discover.projectState !== "" ? Discover.hit(projectId) : null
    readonly property var project: Discover.project !== null && Discover.project.id === projectId ? Discover.project : null
    readonly property var hit: known !== null ? known : project
    readonly property var versions: mine ? Discover.projectVersions : []
    readonly property string descriptionState: mine ? parts.description : "loading"
    readonly property string versionsState: mine ? parts.versions : "loading"
    readonly property bool failed: mine && Discover.projectState === "error"
    // Nothing to show a header for: the page could not be loaded at all.
    readonly property bool bare: failed && hit === null
    readonly property bool missing: Discover.projectError === "missing"
    readonly property int gutter: host.gutter
    // Too narrow for a column of its own: the install button joins the header, the facts get a tab.
    readonly property bool narrow: width < 900
    readonly property real actionWidth: narrow ? 200 : sideWidth
    readonly property real sideWidth: width >= 1400 ? 340 : 288
    readonly property real bodyWidth: narrow ? width : width - sideWidth - 28
    readonly property var rollback: hit && Discover.revision >= 0 ? Discover.canRollback(hit.id) : ({ available: false })
    readonly property bool pack: hit !== null && hit.type === "modpack"
    readonly property bool art: hit !== null && hit.cover !== "" && !bare
    // What a modpack holds, when its site says.
    readonly property var contents: versionsState === "ready" && pack && Discover.revision >= 0 ? Discover.packContents(hit.id, "") : ({ state: "none", count: 0 })
    // Plain values, so the tabs are only rebuilt when these really change.
    readonly property bool hasContents: contents.state !== "none"
    readonly property int contentsCount: contents.count
    readonly property int galleryCount: project ? project.gallery.length : -1
    readonly property int versionCount: versionsState === "ready" ? versions.length : -1

    // The header's own icon and name stand aside while the ones from the result fly in.
    property bool flying: false

    // A tab the page does not offer (a CurseForge pack has no contents) shows the description.
    readonly property string shownTab: tabList.some(t => t.key === tab) ? tab : "description"

    readonly property var tabList: {
        const out = [{ key: "description", label: qsTr("Description"), icon: "file-text" }]
        if (hasContents)
            out.push({ key: "contents", label: qsTr("Contents"), icon: "boxes", count: contentsCount })
        if (galleryCount !== 0)
            out.push({ key: "gallery", label: qsTr("Gallery"), icon: "images", count: galleryCount > 0 ? galleryCount : undefined })
        out.push({ key: "versions", label: qsTr("Versions"), icon: "tag", count: versionCount >= 0 ? versionCount : undefined })
        out.push({ key: "changelog", label: qsTr("Changelog"), icon: "scroll-text" })
        // In a narrow window the facts beside the description get a tab of their own.
        if (narrow)
            out.push({ key: "details", label: qsTr("Details"), icon: "info" })
        return out
    }

    // Puts a project on the sheet. Asked for again, the same one is only loaded again.
    function open(id) {
        if (id === "")
            return
        if (id !== projectId) {
            lightbox.close()
            projectId = id
        }
        tab = host.args.projectTab === "versions" ? "versions" : "description"
        load()
    }

    function load() {
        if (projectId === "" || host.projectId !== projectId)
            return
        Discover.openProject(projectId, host.contextId)
    }

    // Which versions fit depends on the instance, so a change of instance asks again.
    readonly property string contextKey: host.args.packInstanceId || host.contextId
    onContextKeyChanged: Qt.callLater(load)

    // Where the header's icon and name stand, for the ones that fly in from a result.
    function flightTarget() {
        return {
            icon: Qt.rect(icon.x, icon.y, icon.size, icon.size),
            title: Qt.rect(identity.x, identity.y, identity.width, name.height),
            titleSize: name.font.pixelSize,
            ink: identity.ink
        }
    }

    // How long the open page took, for the log and for scripted runs.
    onVersionCountChanged: if (versionCount >= 0) Discover.mark("versionsShown")

    Keys.onEscapePressed: host.closeProject()
    Keys.onPressed: event => {
        const plain = !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier | Qt.ShiftModifier))
        if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier) && view.hit) {
            projectStar.toggle()
            event.accepted = true
        } else if (plain && (event.key === Qt.Key_Down || event.key === Qt.Key_Up)) {
            // The neighbouring result, without going back to the list.
            event.accepted = host.step(event.key === Qt.Key_Down ? 1 : -1)
        }
    }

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

    // Close, where this sits, and the results on either side
    Row {
        id: crumbs
        x: view.gutter - 8
        y: 12
        height: 34
        spacing: 6

        Button {
            id: back
            objectName: "projectBack"
            variant: "ghost"
            iconName: "x"
            text: qsTr("Close")
            tip: qsTr("Back to the results (Esc)")
            onClicked: view.host.closeProject()
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            // Which shelf this came from, as a word: it is a place, not a count.
            text: view.hit ? view.host.labelOf(view.hit.type) : ""
            role: "small"
            color: Theme.textDim
        }
        Item {
            width: 8
            height: 1
        }
        IconButton {
            objectName: "projectPrevious"
            visible: view.host.nearIndex >= 0
            anchors.verticalCenter: parent.verticalCenter
            extent: 30
            iconName: "chevron-up"
            iconSize: 16
            enabled: view.host.nearIndex > 0
            tip: qsTr("Previous result (Up)")
            onClicked: view.host.step(-1)
        }
        IconButton {
            objectName: "projectNext"
            visible: view.host.nearIndex >= 0
            anchors.verticalCenter: parent.verticalCenter
            extent: 30
            iconName: "chevron-down"
            iconSize: 16
            enabled: view.host.nearIndex < view.host.nearCount - 1
            tip: qsTr("Next result (Down)")
            onClicked: view.host.step(1)
        }
        Label {
            visible: view.host.nearIndex >= 0
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("%1 of %2").arg(view.host.nearIndex + 1).arg(view.host.nearCount)
            role: "meta"
            color: Theme.textDim
        }
        // The sites could not be reached and this is what was kept from an earlier visit.
        Row {
            objectName: "projectSaved"
            visible: view.mine && view.parts.saved === true && view.parts.busy !== true
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 8
            spacing: 6

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "wifi-off"
                size: 14
                color: Theme.warning
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Saved copy")
                role: "small"
                color: Theme.textMuted
            }
        }
    }

    // Where an install from this page goes, when the page was opened for one instance.
    Rectangle {
        id: target
        objectName: "projectContext"
        visible: view.host.context !== null && !view.bare
        anchors.right: parent.right
        anchors.rightMargin: view.gutter
        y: 11
        height: 36
        width: Math.min(pillRow.implicitWidth + 16, view.width - crumbs.x - crumbs.width - view.gutter - 20)
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.accentLine
        clip: true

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

    // Until the page has said who this is (a project opened by a link).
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
        y: 56
        width: view.width - view.gutter * 2
        height: view.art ? Math.round(Math.max(176, Math.min(260, width * 0.2))) : 0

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
    // The install button is in the header only when there is no column for it.
    readonly property real identityRoom: view.narrow ? view.actionWidth + (view.art ? 44 : 24) : (view.art ? 24 : 0)

    DiscoverIcon {
        id: icon
        visible: view.hit !== null
        opacity: view.flying ? 0 : 1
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
        width: view.width - x - view.gutter - view.identityRoom
        spacing: 6

        readonly property color ink: view.art ? Theme.onArt : Theme.text
        readonly property color inkSoft: view.art ? Theme.alpha(Theme.onArt, 0.78) : Theme.textMuted

        Label {
            id: name
            width: parent.width
            opacity: view.flying ? 0 : 1
            text: view.hit ? view.hit.title : ""
            role: "display"
            font.pixelSize: view.art ? (view.narrow ? 30 : 38) : view.narrow ? 26 : 30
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

    // Where the actions sit in a narrow window, worked out apart from where the header ends
    // so the two do not wait on each other.
    readonly property real actionsTop: view.art ? view.identityBottom - actions.height : 62
    readonly property real headBottom: view.art ? banner.y + banner.height + 10
        : Math.max(icon.y + icon.height, identity.y + identity.height, view.narrow ? actionsTop + actions.height : 0) + 16
    // In a column of its own the install button sits on the window, not on the picture.
    readonly property bool actionsOnArt: view.art && view.narrow

    // What installing does, and what else can be done with it. Beside the tabs this is the
    // top of a column that stays where it is while the description scrolls.
    Column {
        id: actions
        visible: view.hit !== null && !view.bare
        x: view.narrow ? (view.art ? banner.x + banner.width - 20 - view.actionWidth : view.width - view.gutter - view.actionWidth) : view.width - view.gutter - view.sideWidth
        y: view.narrow ? view.actionsTop : view.headBottom + 6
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
            variant: view.actionsOnArt ? "secondary" : "ghost"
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
            onArt: view.actionsOnArt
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
                onArt: view.actionsOnArt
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

    // The facts, under the install button. They scroll on their own when the window is short.
    Flickable {
        id: factsView
        visible: !view.narrow && !view.bare
        x: actions.x
        y: actions.y + actions.height + 16
        width: view.sideWidth
        height: Math.max(0, view.height - y)
        contentWidth: width
        contentHeight: facts.height + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        SmoothWheel {
            flickable: factsView
        }

        DiscoverProjectSide {
            id: facts
            width: view.sideWidth
            hit: view.hit
            project: view.project
            versions: view.versions
            contextId: view.host.contextId
            onProjectRequested: id => view.host.showProject(id)
        }
    }

    Tabs {
        id: tabs
        objectName: "projectTabs"
        visible: !view.bare
        x: view.gutter
        y: view.headBottom
        width: view.bodyWidth - view.gutter * 2
        tabs: view.tabList
        current: view.shownTab
        onPicked: key => {
            view.tab = key
            current = Qt.binding(() => view.shownTab)
        }
    }

    // The description is kept between projects: its browser is made once, when Discover is
    // first opened, and handed each project's text.
    DiscoverDescription {
        id: description
        x: 0
        y: tabs.y + tabs.height + 14
        width: view.bodyWidth
        height: view.height - y
        visible: view.shownTab === "description" && !view.failed
        hit: view.hit
        project: view.project
        partState: view.descriptionState
        problem: view.mine ? view.parts.descriptionError : ""
        gutter: view.gutter
        onImageClicked: url => lightbox.show([{ url: url, title: "", description: "" }], 0)
        onRetryRequested: view.load()
        onShown: Discover.mark("descriptionShown")
    }

    Loader {
        id: body
        x: 0
        y: description.y
        width: view.bodyWidth
        height: view.height - y
        asynchronous: true
        visible: !view.failed && view.shownTab !== "description"
        sourceComponent: view.shownTab === "gallery" ? galleryTab : view.shownTab === "versions" ? versionsTab : view.shownTab === "changelog" ? changelogTab
            : view.shownTab === "contents" ? contentsTab : view.shownTab === "details" ? detailsTab : null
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
            all: view.versions
            partState: view.versionsState
            problem: view.mine ? view.parts.versionsError : ""
            scope: view.mine ? view.parts.versionsScope : "all"
            gutter: view.gutter
            onRetryRequested: view.load()
        }
    }
    Component {
        id: changelogTab
        DiscoverChangelog {
            hit: view.hit
            versions: view.versions
            partState: view.versionsState
            gutter: view.gutter
            onRetryRequested: view.load()
        }
    }
    Component {
        id: detailsTab
        Flickable {
            id: details
            contentWidth: width
            contentHeight: narrowFacts.height + 40
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            SmoothWheel {
                flickable: details
            }

            DiscoverProjectSide {
                id: narrowFacts
                x: view.gutter
                y: 4
                width: Math.min(520, view.width - view.gutter * 2)
                hit: view.hit
                project: view.project
                versions: view.versions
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
        readonly property real span: view.bare ? view.width : view.bodyWidth
        x: Math.round((span - width) / 2)
        y: lead
        width: room >= 400 ? span : room >= 300 ? 340 : 290
        height: Math.min(390, room)
        visible: view.failed
        iconName: view.missing ? "search-x" : Discover.projectError === "rateLimited" ? "hourglass" : Discover.projectError === "server" ? "server-crash" : "wifi-off"
        scene: Qt.resolvedUrl(view.missing ? "scene-noresults.png" : "scene-offline.png")
        title: view.missing ? qsTr("Project not found") : qsTr("Can't load this page")
        detail: view.missing ? qsTr("It may have been removed or renamed, or the link points to the wrong place.")
            : Discover.projectError === "rateLimited" ? qsTr("The site asked us to slow down. Try again in a moment.")
            : Discover.projectError === "server" ? qsTr("The site answered with an error, so this one is on their side. It usually clears up within minutes.")
            : view.bare ? qsTr("Check your connection and try again.") : qsTr("Check your connection. The header above is what the search already knew.")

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
            onClicked: view.host.closeProject()
        }
    }

    DiscoverLightbox {
        id: lightbox
    }
}
