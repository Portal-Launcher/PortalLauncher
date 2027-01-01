import QtQuick
import QtQuick.Window
import QtWebEngine
import Portal
import Portal.Backend
import "store"

// The description tab: the author's page in a browser that scrolls itself. One
// browser is made when Discover is first opened and kept; each project hands it
// new text. The browser is never taller than the tab. Drawn
// at the height of the whole text, a long description asked the graphics card
// for a surface tens of thousands of pixels tall, and Chromium stopped the app.
Item {
    id: desc

    property Item host: null
    property var hit: null
    property var project: null
    // Where the description itself stands. CurseForge sends it apart from the project.
    property string partState: "loading"
    property string problem: ""
    property int gutter: 28

    signal imageClicked(string url)
    signal retryRequested()
    signal shown()

    readonly property real mainWidth: Math.min(width >= 1200 ? 1040 : 840, width - gutter * 2)
    // There is text to show, and it is the browser that has it.
    readonly property bool hasText: project !== null && partState === "ready"
    property string shownId: ""
    readonly property bool showing: hasText && shownId === project.id
    // The text can be in the project before its part says it is ready (and the other way round).
    onHasTextChanged: browser.loadDescription()
    readonly property string documentHtml: "<!doctype html><html><head><meta charset='utf-8'>"
        + "<meta name='referrer' content='strict-origin-when-cross-origin'>"
        + "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; img-src https: http:; media-src https: http:; "
        + "style-src 'unsafe-inline'; script-src 'none'; frame-src https://www.youtube.com https://youtube.com https://www.youtube-nocookie.com https://youtube-nocookie.com https://player.vimeo.com; "
        + "base-uri 'none'; form-action 'none'; object-src 'none'\">"
        + "<style>html{overflow-y:auto;overflow-x:hidden;scrollbar-width:none}"
        + "html,body{margin:0;padding:0;background:" + Theme.window + ";color:" + Theme.textMuted + ";font:14px/1.6 'Segoe UI',sans-serif}"
        + "*{box-sizing:border-box}article{display:flow-root;overflow-wrap:anywhere;padding:2px 14px 40px 0}"
        + "a{color:" + Theme.accentText + ";text-decoration:none}a:hover{text-decoration:underline}"
        + "h1,h2,h3,h4,h5,h6{color:" + Theme.text + ";line-height:1.3}"
        + "h1,h2{font-size:22px}h3{font-size:18px}p{margin:8px 0 12px}li{margin-bottom:4px}"
        + "img{max-width:100%;vertical-align:middle}img:not([height]),img[width][height]{height:auto}video{max-width:100%;height:auto}"
        + "iframe{display:block;width:100%;max-width:100%;aspect-ratio:16/9;height:auto;border:0;margin:12px 0}"
        + "table{max-width:100%;border-collapse:collapse}td,th{padding:6px;border:1px solid " + Theme.textDim + "}"
        + "pre{white-space:pre-wrap;padding:12px;background:" + Theme.raised + ";border-radius:6px}"
        + "blockquote{margin:12px 0;padding-left:16px;border-left:3px solid " + Theme.accentText + "}"
        + "summary{cursor:pointer}hr{border:0;border-top:1px solid " + Theme.textDim + "}"
        + "</style></head><body><article id='portal-description' data-key='" + (project ? encodeURIComponent(project.id) : "") + "'>" + (project ? project.description : "") + "</article></body></html>"

    // The text goes out at the top once what comes after it comes in.
    clip: past > 0

    Accessible.role: Accessible.Document
    Accessible.name: qsTr("Description")

    // How far the text and what comes after it have moved up together, and where that is heading.
    property real past: 0
    property real goal: 0
    // How tall the text is on its page, as the page says; 0 until it has.
    property real textHeight: 0
    readonly property bool measured: textHeight > 0
    // What does not fit under the text. The text of a short description takes no more room than it needs.
    readonly property real room: after.there ? Math.max(0, browser.height + after.implicitHeight + 40 - height) : 0
    readonly property real textRoom: Math.max(0, textHeight - browser.height)
    // The whole way down, and how much of it is behind.
    readonly property real whole: textRoom + room
    readonly property real at: browser.scrollPosition.y + past
    readonly property bool beyond: past > 0
    onBeyondChanged: browser.runJavaScript("window.portalAtEnd = " + beyond + (beyond ? "; window.scrollTo({ top: 1e7, behavior: 'instant' })" : ""), WebEngineScript.ApplicationWorld)
    onRoomChanged: {
        goal = Math.min(goal, room)
        past = Math.min(past, room)
    }

    SmoothedAnimation {
        id: glide
        target: desc
        property: "past"
        velocity: -1
        duration: Theme.wheel
        easing.type: Easing.OutCubic
    }
    function reach(to, smoothly) {
        goal = Math.max(0, Math.min(room, to))
        glide.stop()
        if (!smoothly || Theme.reduceMotion) {
            past = goal
            return
        }
        glide.to = goal
        glide.start()
    }
    function scrollText(how, smoothly) {
        browser.runJavaScript("window." + how.replace("%", smoothly && !Theme.reduceMotion ? "smooth" : "instant"), WebEngineScript.ApplicationWorld)
    }
    // By this much, from wherever it is: up again it is the text's turn once what comes after it is out of the way.
    function turn(by, fine) {
        if (by < 0 && goal <= 0) {
            scrollText("scrollBy({ top: " + Math.round(by) + ", behavior: '%' })", !fine)
            return
        }
        reach(goal + by, !fine)
    }
    function scrollTo(y, smoothly) {
        scrollText("scrollTo({ top: " + Math.round(Math.min(y, textRoom)) + ", behavior: '%' })", smoothly)
        reach(y - textRoom, smoothly)
    }

    // A controller's right stick, every frame it leans: the page scrolls by as much as a list would.
    function padScroll(x, y) {
        if (!desc.showing || Math.abs(y) < 0.01)
            return false
        const by = y * 1600 / 60
        if (past > 0 || by > 0 && browser.atEnd)
            reach(past + by, false)
        else
            scrollText("scrollBy(0, " + Math.round(by) + ")", false)
        return true
    }

    // Waiting for the text to arrive, or for the browser to have it.
    Column {
        visible: !desc.showing && desc.partState !== "error"
        x: desc.gutter
        y: 4
        width: desc.mainWidth
        spacing: 12

        Skeleton { width: parent.width * 0.92; height: 14 }
        Skeleton { width: parent.width * 0.84; height: 14 }
        Skeleton { width: parent.width * 0.9; height: 14 }
        Skeleton { width: parent.width; height: width * 0.5; radius: Theme.radiusLg }
        Skeleton { width: parent.width * 0.6; height: 14 }
        Skeleton { width: parent.width * 0.78; height: 14 }
    }

    DiscoverPartError {
        visible: desc.partState === "error"
        x: desc.gutter
        y: 4
        title: qsTr("The description could not be loaded.")
        problem: desc.problem
        onRetryRequested: desc.retryRequested()
    }

    WebEngineView {
        id: browser
        objectName: "projectDescriptionBrowser"
        x: desc.gutter
        y: -desc.past
        width: desc.mainWidth
        // Never taller than the tab, and no taller than its text.
        height: desc.measured ? Math.min(desc.height, desc.textHeight) : desc.height
        readonly property bool atEnd: scrollPosition.y >= desc.textHeight - height - 1
        // Always there, so the browser has set up its drawing before the first project is
        // opened; seen once the text is the one on its page, so the page of the project
        // before never shows under a new name.
        enabled: desc.showing
        opacity: desc.showing ? 1 : 0
        // In softly, out at once: the text of the project before is not left to fade under a new name.
        Behavior on opacity {
            enabled: desc.showing
            NumberAnimation { duration: Theme.fast }
        }
        activeFocusOnTab: desc.showing
        // Read with the right stick or the triggers (padScroll above): the pad's arrows would
        // stay inside the page and never come out.
        readonly property bool padSkip: true
        property string html: desc.documentHtml
        // What the browser was last handed, so the same project opened again is not loaded again.
        property string handed: ""
        property string handedId: ""
        backgroundColor: Theme.window
        // No profile of its own: Qt's default one keeps nothing on disk, and making one
        // per page warned on every open (WebEngineProfile) or crashed when it was not ready
        // yet (WebEngineProfilePrototype).
        userScripts.collection: [{
            name: "description-layout",
            injectionPoint: WebEngineScript.DocumentReady,
            worldId: WebEngineScript.ApplicationWorld,
            runsOnSubFrames: false,
            // A picture is never drawn larger than it is: a badge stretched to the column by its
            // author's width attribute turns into a blurred banner otherwise.
            // The page says when its text has been drawn, by its title: the pictures in a long
            // description go on arriving for seconds, and the text is not kept waiting for them.
            sourceCode: "const article = document.getElementById('portal-description'); if(article) {"
                + "const ready = () => { document.title = 'portal-ready:' + article.dataset.key; };"
                + "requestAnimationFrame(() => requestAnimationFrame(ready)); setTimeout(ready, 150);"
                // How tall it is, each time a picture or a wider window changes that; not before it was said to be ready.
                // While what comes after the text is in sight, the text stays at its end, however it is laid out anew.
                + "const keep = () => { if (window.portalAtEnd) window.scrollTo({ top: 1e7, behavior: 'instant' }); }; window.addEventListener('resize', keep);"
                + "setTimeout(() => new ResizeObserver(() => { keep(); document.title = 'portal-size:' + Math.ceil(article.getBoundingClientRect().height) + ':' + article.dataset.key; }).observe(article), 160);"
                + "const fit = img => { if (img.naturalWidth > 0 && img.getBoundingClientRect().width > img.naturalWidth) { img.style.width = img.naturalWidth + 'px'; img.style.height = 'auto'; } };"
                + "article.querySelectorAll('img').forEach(img => { if (img.complete) fit(img); else img.addEventListener('load', () => fit(img)); });"
                // Numbered, since a title that stays the same is not told again: the same picture pressed twice.
                + "let press = 0;"
                + "article.addEventListener('click', event => { const img = event.target.closest('img');"
                + "if(img && !img.closest('a')) { event.preventDefault(); document.title = 'portal-image:' + (++press) + ':' + img.currentSrc; } }); }"
        }]
        settings.localContentCanAccessFileUrls: false
        settings.localContentCanAccessRemoteUrls: false
        settings.javascriptCanAccessClipboard: false
        settings.javascriptCanOpenWindows: false
        settings.localStorageEnabled: false
        settings.pluginsEnabled: false
        settings.navigateOnDropEnabled: false
        settings.showScrollBars: false
        settings.playbackRequiresUserGesture: true
        settings.focusOnNavigationEnabled: false
        settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes

        function loadDescription() {
            if (!desc.hasText)
                return
            if (html === handed) {
                // Already on its page (or on its way there).
                if (!loading)
                    arrived(handedId)
                return
            }
            handed = html
            handedId = desc.project.id
            desc.textHeight = 0
            desc.reach(0, false)
            loadHtml(html, desc.hit && desc.hit.source === "curseforge" ? "https://www.curseforge.com/" : desc.hit && desc.hit.source === "github" ? "https://github.com/" : "https://modrinth.com/")
        }
        onHtmlChanged: loadDescription()
        Component.onCompleted: {
            // An empty page, so the browser and its process are up before the first project is opened.
            if (!desc.hasText)
                loadHtml("<!doctype html><html><body style=\"background:" + Theme.window + "\"></body></html>", "https://modrinth.com/")
            loadDescription()
        }
        onLoadingChanged: info => {
            if (info.status === WebEngineView.LoadStartedStatus)
                return
            if (!desc.hasText)
                return
            // The page that just finished is not this text (the empty first page, or text
            // that changed on the way): the text is handed over now.
            if (html !== handed) {
                loadDescription()
                return
            }
            // Failed or not, the wait is over; a page that failed shows what it has.
            arrived(handedId)
        }
        onTitleChanged: {
            if (title.startsWith("portal-image:"))
                desc.imageClicked(title.slice(title.indexOf(":", 13) + 1))
            else if (title.startsWith("portal-ready:"))
                arrived(decodeURIComponent(title.slice(13)))
            else if (title.startsWith("portal-size:")) {
                const cut = title.indexOf(":", 12)
                // The page of the project before may still say something.
                if (html === handed && decodeURIComponent(title.slice(cut + 1)) === handedId)
                    desc.textHeight = Number(title.slice(12, cut))
            }
        }
        // The text of `id` is on the page.
        function arrived(id) {
            if (!desc.hasText || html !== handed || id !== handedId || id !== desc.project.id)
                return
            desc.shownId = id
            desc.shown()
        }
        onNavigationRequested: request => {
            if (!request.isMainFrame)
                return
            if (request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation) {
                request.reject()
                App.openExternal(request.url.toString())
            } else if (request.navigationType !== WebEngineNavigationRequest.TypedNavigation)
                request.reject()
        }
        onNewWindowRequested: request => App.openExternal(request.requestedUrl.toString())
        onPermissionRequested: permission => permission.deny()
        onFileDialogRequested: request => { request.accepted = true; request.dialogReject() }
        onAuthenticationDialogRequested: request => { request.accepted = true; request.dialogReject() }
        onJavaScriptDialogRequested: request => { request.accepted = true; request.dialogReject() }
        onContextMenuRequested: request => { request.accepted = true }
    }
    // What comes after the text. The text scrolls inside its browser; at its end the browser itself moves up and this comes
    // after it. Both are placed here, in the same frame, so they are one page whatever the browser is still drawing.
    Item {
        id: strip
        x: desc.gutter
        width: desc.mainWidth
        height: desc.height
        clip: true
        visible: desc.showing

        StoreRelated {
            id: after
            y: browser.height - desc.past
            width: parent.width - 14
            height: implicitHeight
            host: desc.host
            hit: desc.hit
            wanted: desc.showing && desc.enabled && desc.measured
        }
        // Come to with the keyboard, it is brought into sight.
        readonly property bool within: {
            for (let p = desc.Window.activeFocusItem; p; p = p.parent) {
                if (p === after)
                    return true
            }
            return false
        }
        onWithinChanged: if (within) desc.scrollTo(desc.whole, true)
    }
    // The wheel turns the text by itself for as long as there is any, and what comes after it from here.
    Item {
        x: desc.gutter
        width: desc.mainWidth
        height: desc.height
        visible: desc.showing && desc.room > 0

        WheelHandler {
            id: turner
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            // Everything else goes on to the browser below.
            blocking: desc.past > 0 || desc.goal > 0 || browser.atEnd
            onWheel: event => {
                if (!blocking)
                    return
                const fine = event.pixelDelta.y !== 0
                desc.turn(fine ? -event.pixelDelta.y : -event.angleDelta.y * 100 / 120, fine)
            }
        }
    }
    ScrollBar {
        id: bar
        objectName: "projectDescriptionBar"
        x: desc.gutter + desc.mainWidth - width
        height: desc.height
        visible: desc.showing && size < 1
        orientation: Qt.Vertical
        size: Math.min(1, desc.height / Math.max(1, desc.whole + desc.height))
        active: hovered || pressed || recently.running
        onPositionChanged: if (pressed) desc.scrollTo(position / Math.max(0.0001, 1 - size) * desc.whole, false)
        Binding {
            target: bar
            property: "position"
            value: desc.whole > 0 ? Math.min(1, desc.at / desc.whole) * (1 - bar.size) : 0
            when: !bar.pressed
            restoreMode: Binding.RestoreNone
        }
        Timer { id: recently; interval: 900 }
        Connections {
            target: desc
            function onAtChanged() { recently.restart() }
        }
    }
    FocusRing {
        anchors.fill: undefined
        x: browser.x - 4
        width: browser.width + 8
        y: browser.y
        height: browser.height
        ringRadius: Theme.radiusLg
        visible: browser.activeFocus
    }


}
