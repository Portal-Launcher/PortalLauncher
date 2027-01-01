import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "reviews"
import "DiscoverUtil.js" as Util
import "reviews/ReviewWords.js" as ReviewWords

// One project, as the sheet that rises over the results: who made it, what it
// does, what installing it will do, and its pictures, versions and changelog.
// The sheet is made once and kept; opening a project hands it a new id. The
// header comes from what the search already knew, so it is never empty, and
// each part of the page (description, versions, who made it) fills in as its
// own request answers, with its own placeholder and its own failure.
FocusScope {
    id: view

    required property Item host

    Accessible.role: Accessible.Pane
    Accessible.name: hit ? qsTr("%1, project page").arg(hit.title) : qsTr("Project page")
    Accessible.description: (host.nearIndex >= 0 ? qsTr("Result %1 of %2. Alt with Up or Down goes to the one before or after. ").arg(host.nearIndex + 1).arg(host.nearTotal) : "")
        + (mine && parts.saved === true ? qsTr("The sites could not be reached; this is the copy kept from an earlier visit. ") : "") + qsTr("Esc closes.")

    // A step to the result before or after moves the page a little that way, so the change
    // has a direction; the header's new height arrives inside the same movement.
    property real stepShift: 0
    property real stepFade: 1
    transform: Translate { y: view.stepShift }
    opacity: stepFade

    ParallelAnimation {
        id: stepIn
        NumberAnimation { target: view; property: "stepShift"; to: 0; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        NumberAnimation { target: view; property: "stepFade"; to: 1; duration: Theme.fast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
    }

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
    readonly property bool missing: failed && Discover.projectError === "missing"
    readonly property int gutter: host.gutter
    // Too narrow for a column of its own: the install button joins the header, the facts get a tab.
    readonly property bool narrow: width < 900
    readonly property real actionWidth: narrow ? 200 : sideWidth
    readonly property real sideWidth: width >= 1400 ? 340 : 288
    readonly property real bodyWidth: narrow ? width : width - sideWidth - 28
    readonly property var rollback: hit && Discover.revision >= 0 ? Discover.canRollback(hit.id) : ({ available: false })
    readonly property bool pack: hit !== null && hit.type === "modpack"
    // A pack from the releases of a GitHub repository: nobody has checked it, and Portal's own lists and reviews are
    // about what is on the two sites.
    readonly property bool github: projectId.startsWith("gh:")
    readonly property bool nothingToInstall: github && versionsState === "ready" && versions.length === 0
    readonly property bool art: hit !== null && hit.cover !== "" && !bare
    // What a modpack holds, when its site says.
    readonly property var contents: versionsState === "ready" && pack && Discover.revision >= 0 ? Discover.packContents(hit.id, "") : ({ state: "none", count: 0 })
    // Plain values, so the tabs are only rebuilt when these really change.
    readonly property bool hasContents: contents.state !== "none"
    readonly property int contentsCount: contents.count
    // The pictures the author added, then the videos in the description.
    readonly property var gallery: project ? project.gallery.concat(Discover.videosIn(project.description || "")) : []
    readonly property int galleryCount: project ? gallery.length : -1
    readonly property int versionCount: versionsState === "ready" ? versions.length : -1

    // What an install would take, to show its items before there is one. A mod for players only adds none.
    readonly property bool mayHaveItems: hit !== null && !github && (hit.type === "datapack" || (hit.type === "mod" && hit.serverSide !== "unsupported"))
    readonly property var insideFile: mayHaveItems && versionsState === "ready" ? Discover.fileToLookInto(projectId, host.contextId) : ({})
    readonly property bool hasInside: insideFile.url !== undefined

    RecipeLookup {
        id: inside
        file: view.insideFile
        active: view.shownTab === "items"
    }

    // The header's own icon and name stand aside while the ones from the result fly in.
    property bool flying: false
    // Whether an icon is among them; a card with a picture hands over only its name.
    property bool flyingIcon: true

    // A tab the page does not offer (a CurseForge pack has no contents) shows the description.
    readonly property string shownTab: tabList.some(t => t.key === tab) ? tab : tabList[0].key

    readonly property var tabList: {
        const out = []
        // A repository without a README has nothing to say there.
        if (!github || descriptionState !== "ready" || (project && project.description !== ""))
            out.push({ key: "description", label: qsTr("Description"), icon: "file-text" })
        if (hasContents)
            out.push({ key: "contents", label: qsTr("Contents"), icon: "boxes", count: contentsCount })
        if (hasInside)
            out.push({ key: "items", label: qsTr("Items"), icon: "box" })
        if (galleryCount !== 0)
            out.push({ key: "gallery", label: qsTr("Gallery"), icon: "images", count: galleryCount > 0 ? galleryCount : undefined })
        out.push({ key: "versions", label: qsTr("Versions"), icon: "tag", count: versionCount >= 0 ? versionCount : undefined })
        out.push({ key: "changelog", label: qsTr("Changelog"), icon: "scroll-text" })
        if (Reviews.offered && !github)
            out.push({ key: "reviews", label: qsTr("Reviews"), icon: "message-square" })
        // In a narrow window the facts beside the description get a tab of their own.
        if (narrow)
            out.push({ key: "details", label: qsTr("Details"), icon: "info" })
        return out
    }

    // Puts a project on the sheet. Asked for again, the same one is only loaded again.
    function open(id, dir) {
        if (id === "")
            return
        if (id !== projectId) {
            lightbox.close()
            projectId = id
            if (dir && !Theme.reduceMotion) {
                stepShift = dir * Theme.rise * 2
                stepFade = Theme.enterFrom + (1 - Theme.enterFrom) / 2
                stepIn.restart()
            }
        }
        tab = host.args.projectTab === "versions" || host.args.projectTab === "reviews" ? host.args.projectTab : "description"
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

    // Where a controller starts on the sheet, since the sheet itself shows no focus: what to do
    // with the project first (Open instance, then its main button), else the star, else Close.
    function focusStart() {
        if (openInstanceButton.visible) {
            openInstanceButton.forceActiveFocus(Qt.TabFocusReason)
            return
        }
        if (actions.visible && projectAction.focusButton(Qt.TabFocusReason))
            return
        if (actions.visible && starRow.visible && projectStar.enabled) {
            projectStar.forceActiveFocus(Qt.TabFocusReason)
            return
        }
        back.forceActiveFocus(Qt.TabFocusReason)
    }

    // A controller's arrows come here while the sheet itself has the keyboard (opened before its
    // buttons were there, or given back by the picture viewer): they go onto the page.
    readonly property bool padArrows: true

    // The right stick reads the description, which is a browser and not a list the shell can
    // scroll, unless the keyboard is in something that scrolls of its own.
    function padScroll(x, y) {
        if (view.shownTab !== "description" || !description.item || typeof description.item.padScroll !== "function")
            return false
        for (let p = view.Window.activeFocusItem; p && p !== view; p = p.parent) {
            if (p.contentY !== undefined && p.contentItem !== undefined && p.contentHeight > p.height + 1)
                return false
        }
        return description.item.padScroll(x, y)
    }

    Keys.onEscapePressed: host.closeProject()
    Keys.onPressed: event => {
        const plain = !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier | Qt.ShiftModifier))
        const arrow = event.key === Qt.Key_Down || event.key === Qt.Key_Up || event.key === Qt.Key_Left || event.key === Qt.Key_Right
        if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier) && view.hit && !view.github) {
            projectStar.toggle()
            event.accepted = true
        } else if (Pad.active && arrow && view.Window.activeFocusItem === view) {
            view.focusStart()
            event.accepted = true
        } else if (plain && (event.key === Qt.Key_Down || event.key === Qt.Key_Up) && view.Window.activeFocusItem === view) {
            // The neighbouring result, without going back to the list. Only while nothing on the
            // page has the keyboard: once a tab, a list or a button has it, the arrows are theirs.
            event.accepted = host.step(event.key === Qt.Key_Down ? 1 : -1)
        }
    }

    // For scripted runs of the lab.
    function probeLarge() { return lightbox.visible ? lightbox.probe() : null }
    function lab(c) {
        if (c.op === "tab")
            tab = c.name
        else if (c.op === "lightbox" && project)
            lightbox.show(gallery, c.index || 0)
        else if (c.op === "items" && body.item && body.item.lab)
            body.item.lab(c)
        else if (c.op === "focusBody" && body.item)
            body.item.forceActiveFocus(Qt.TabFocusReason)
    }

    DiscoverCardState {
        id: card
        hit: view.hit
        contextId: view.host.contextId
    }

    // The way back, where this sits, and the results on either side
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
            iconName: "arrow-left"
            text: qsTr("Back")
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
            tip: qsTr("Previous result")
            onClicked: view.host.step(-1)
        }
        IconButton {
            objectName: "projectNext"
            visible: view.host.nearIndex >= 0
            anchors.verticalCenter: parent.verticalCenter
            extent: 30
            iconName: "chevron-down"
            iconSize: 16
            enabled: view.host.nearIndex < view.host.nearCount - 1 || (view.host.nearMode === "results" && Discover.hasMore)
            tip: qsTr("Next result")
            onClicked: view.host.step(1)
        }
        Label {
            visible: view.host.nearIndex >= 0
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("%1 of %2").arg(view.host.nearIndex + 1).arg(Util.shortCount(view.host.nearTotal))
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

            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Saved copy: the sites could not be reached")

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "wifi-off"
                size: 14
                color: Theme.warning
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Saved copy")
                role: "meta"
                color: Theme.warning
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
        width: Math.max(0, Math.min(pillRow.implicitWidth + 16, view.width - crumbs.x - crumbs.width - view.gutter - 20))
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
                id: contextName
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, Math.max(60, view.width * 0.3))
                text: view.host.context ? view.host.context.name : ""
                role: "strong"
                font.weight: Font.DemiBold

                HoverHandler {
                    id: contextHover
                    enabled: contextName.truncated
                }
                Tip {
                    text: contextName.text
                    shown: contextHover.hovered
                }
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
    // And the install column beside it, in the shape it will have.
    Column {
        visible: view.hit === null && !view.failed && !view.narrow
        x: view.width - view.gutter - view.sideWidth
        y: 166
        width: view.sideWidth
        spacing: 12

        Skeleton { width: parent.width; height: 40; radius: Theme.radius }
        Skeleton { width: parent.width; height: 34; radius: Theme.radius }
        Item { width: 1; height: 8 }
        Repeater {
            model: view.hit === null && !view.failed && !view.narrow ? 4 : 0
            Skeleton { width: parent.width * (0.5 + 0.1 * (index % 3)); height: 12 }
        }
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
            scrimFrom: 0.08
            scrimTo: 0.7
            // Into the obsidian the banner stands on, not into flat black.
            scrimTone: Theme.obsidian
            fade: true
        }
        // The picture steps back further from the side the words start on, so they read on the
        // busiest art. All of it: a layer that ends below the top draws a line across the picture.
        Rectangle {
            visible: view.art
            anchors.fill: parent
            radius: Theme.radiusLg
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.82) }
                GradientStop { position: 0.6; color: Theme.alpha(Theme.obsidian, 0.62) }
                GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.3) }
            }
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
        opacity: view.flying && view.flyingIcon ? 0 : 1
        x: view.art ? banner.x + 20 : view.gutter
        y: view.art ? view.identityBottom - size - 2 : 60
        size: view.art ? 64 : 72
        source: view.hit ? view.hit.icon : ""
        name: view.hit ? view.hit.title : ""
    }

    Column {
        id: identity
        visible: !view.bare && view.hit !== null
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

            // The whole name, when two lines are not enough for it.
            HoverHandler {
                id: nameHover
                enabled: name.truncated
            }
            Tip {
                text: name.text
                shown: nameHover.hovered
            }
        }
        // What is under the name waits for it to land, so nothing crosses it on the way.
        Row {
            spacing: 10
            height: 20
            opacity: view.flying ? 0 : 1

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }

            Label {
                id: byLine
                readonly property var maker: view.hit !== null ? Creators.makerOf(view.project !== null && !view.hit.authorId ? view.project : view.hit) : ({})
                readonly property bool opens: maker.key !== undefined
                function openMaker() { view.host.openCreator(maker) }

                anchors.verticalCenter: parent.verticalCenter
                text: view.hit ? qsTr("by %1").arg(view.hit.author) : ""
                color: identity.inkSoft
                font.underline: makerHover.hovered || activeFocus
                activeFocusOnTab: opens

                Accessible.role: opens ? Accessible.Link : Accessible.StaticText
                Accessible.name: text
                Accessible.onPressAction: if (opens) openMaker()
                Keys.onReturnPressed: openMaker()
                Keys.onSpacePressed: openMaker()

                HoverHandler {
                    id: makerHover
                    enabled: byLine.opens
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    enabled: byLine.opens
                    onTapped: byLine.openMaker()
                }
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
            opacity: view.flying ? 0 : 1

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }

            Row {
                visible: view.hit !== null && view.hit.downloads >= 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "download"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit ? Util.shortCount(view.hit.downloads) : ""; role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                visible: view.hit !== null && view.hit.follows >= 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: view.github ? "star" : "heart"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit && view.hit.follows >= 0 ? Util.shortCount(view.hit.follows) : ""; role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
            Row {
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "history"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: view.hit ? qsTr("Updated %1").arg(Format.agoInside(view.hit.updated)) : ""; role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
            // What players on Portal think. Leads to the reviews.
            RatingMark {
                objectName: "projectRating"
                hit: view.github ? null : view.hit
                worded: true
                ink: identity.inkSoft
                inkSoft: identity.inkSoft
                anchors.verticalCenter: parent.verticalCenter

                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: view.tab = "reviews"
                }
            }
            // Friends who are in it right now. Leads to the first of them.
            Row {
                objectName: "friendsInPack"
                visible: view.friendsHere.length > 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "gamepad-2"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: ReviewWords.playing(view.friendsHere); role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }

                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: People.open(view.friendsHere[0].userId, view.friendsHere[0].name)
                }
            }
            // A friend's name says more than a number.
            Row {
                objectName: "friendsSay"
                readonly property string said: view.hit !== null && !view.github && Reviews.revision >= 0 ? ReviewWords.friends(Reviews.friendsSay(view.hit)) : ""
                visible: said.length > 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "users"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: parent.said; role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }

                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: view.tab = "reviews"
                }
            }
            Row {
                visible: view.contents.count > 0
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "boxes"; size: 13; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
                Label { text: qsTr("%Ln projects inside", "", view.contents.count); role: "meta"; color: identity.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            }
        }
    }

    // Where the actions sit in a narrow window, worked out apart from where the header ends
    // so the two do not wait on each other.
    readonly property real actionsTop: view.art ? view.identityBottom - actions.height : 62
    readonly property real headBottom: view.art ? banner.y + banner.height + 10
        : Math.max(icon.y + icon.height, identity.y + identity.height, view.narrow ? actionsTop + actions.height : 0) + 16
    // Friends in this very pack right now.
    readonly property var friendsHere: view.hit !== null && view.pack && Friends.packsRevision >= 0 ? Friends.inPack(view.hit.id) : []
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
            objectName: "projectJoinFriend"
            readonly property var friend: view.friendsHere.find(f => f.canJoin) || null
            visible: friend !== null
            width: parent.width
            iconName: "users"
            text: friend === null ? "" : friend.world === "ask" ? qsTr("Ask %1 to join").arg(friend.name) : qsTr("Join %1").arg(friend.name)
            onClicked: Friends.join(friend.userId)
        }
        Button {
            id: openInstanceButton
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
            id: projectAction
            objectName: "projectAction"
            visible: !view.nothingToInstall
            width: parent.width
            buttonWidth: parent.width
            card: card
            emphasized: true
            captionLines: 3
            onArt: view.actionsOnArt
            // Here the button is a stop of its own: nothing else on the page opens it.
            takesFocus: true
            onInstallRequested: anchor => view.host.install(view.hit, anchor)
            onKeyboardLost: (starRow.visible ? projectStar : back).forceActiveFocus(Qt.TabFocusReason)
        }
        Row {
            objectName: "projectUnchecked"
            visible: view.github && !view.nothingToInstall
            width: parent.width
            spacing: 8

            Icon {
                y: 2
                name: "shield-alert"
                size: 14
                color: Theme.warning
            }
            Label {
                width: parent.width - 22
                text: qsTr("Packs on GitHub are not checked by Modrinth or CurseForge. Only install one from somebody you trust.")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
        // Kept for every instance, and the lists it is in.
        Row {
            id: starRow
            visible: !view.github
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
        y: view.nothingToInstall ? actions.y : actions.y + actions.height + 16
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
            visible: view.hit !== null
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
        fits: true
        tabs: view.tabList
        current: view.shownTab
        onPicked: key => {
            view.tab = key
            current = Qt.binding(() => view.shownTab)
        }
    }

    // The first project creates the description view. Later projects reuse it.
    DiscoverDescription {
        id: description
        x: 0
        y: tabs.y + tabs.height + 14
        width: view.bodyWidth
        height: view.height - y
        // Stood aside rather than hidden: a browser that is hidden stops drawing, and the first
        // frame after it is shown again is black. This way it is ready the moment it is wanted.
        readonly property bool wanted: view.shownTab === "description" && !view.failed
        opacity: wanted ? 1 : 0
        enabled: wanted
        Accessible.ignored: !wanted
        host: view.host
        hit: view.hit
        project: view.project
        partState: view.descriptionState
        problem: view.mine ? view.parts.descriptionError : ""
        gutter: view.gutter
        onImageClicked: url => lightbox.show([{ url: "image://discover/" + encodeURIComponent(url), title: "", description: "" }], 0)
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
            : view.shownTab === "reviews" ? reviewsTab : view.shownTab === "contents" ? contentsTab : view.shownTab === "items" ? itemsTab : view.shownTab === "details" ? detailsTab : null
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
        id: itemsTab
        RecipeBrowser {
            lookup: inside
            gutter: view.gutter
            begin: 4
            preview: true
            from: qsTr("From %1 for Minecraft %2").arg(view.insideFile.number || "").arg(view.insideFile.gameVersion || "")
        }
    }
    Component {
        id: galleryTab
        DiscoverGallery {
            project: view.project
            items: view.gallery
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
            problem: view.mine ? view.parts.versionsError : ""
            gutter: view.gutter
            onRetryRequested: view.load()
        }
    }
    Component {
        id: reviewsTab
        ReviewsTab {
            host: view.host
            // Its page says which project it is when it was opened by the word in its address.
            hit: view.project !== null ? view.project : view.hit
            versions: view.versions
            gutter: view.gutter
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
        art: true
        title: view.missing && view.github ? qsTr("Repository not found") : view.missing ? qsTr("Project not found") : qsTr("Can't load this page")
        readonly property string said: view.failed ? Discover.siteProblem(view.projectId, Discover.projectError) : ""
        detail: said !== "" ? said : view.missing ? qsTr("It may have been removed or renamed, or the link points to the wrong place.")
            : Discover.projectError === "rateLimited" ? qsTr("The site asked us to slow down. Try again in a moment.")
            : Discover.projectError === "server" ? qsTr("The site had an error. Try again in a few minutes.")
            : view.bare ? qsTr("Check your connection and try again.") : qsTr("Check your connection. Only the basics from the search are shown.")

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
            visible: !(view.missing && view.bare)
            text: qsTr("Back")
            onClicked: view.host.closeProject()
        }
    }

    DiscoverLightbox {
        id: lightbox
    }
}
