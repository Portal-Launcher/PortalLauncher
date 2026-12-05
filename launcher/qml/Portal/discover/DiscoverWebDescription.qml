import QtQuick
import QtWebEngine
import Portal
import Portal.Backend

// The description tab: the author's page in a browser that scrolls itself, and
// the card of facts beside it. The browser is never taller than the tab. Drawn
// at the height of the whole text, a long description asked the graphics card
// for a surface tens of thousands of pixels tall, and Chromium stopped the app.
Item {
    id: desc

    property var hit: null
    property var project: null
    property int gutter: 28
    // Off in a narrow window, where the facts have a tab of their own.
    property bool showSide: true
    property string contextId: ""

    signal imageClicked(string url)
    signal projectRequested(string projectId)

    // A wide window gives both columns more, and the facts keep to the right edge, under the install button.
    readonly property real sideWidth: width >= 1500 ? 360 : 268
    readonly property real columnCap: width >= 1500 ? 1040 : 720
    readonly property real mainWidth: showSide ? Math.min(columnCap, width - gutter * 2 - sideWidth - 28) : Math.min(columnCap + 120, width - gutter * 2)
    readonly property string documentHtml: "<!doctype html><html><head><meta charset='utf-8'>"
        + "<meta name='referrer' content='strict-origin-when-cross-origin'>"
        + "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; img-src https: http:; media-src https: http:; "
        + "style-src 'unsafe-inline'; script-src 'none'; frame-src https://www.youtube.com https://youtube.com https://www.youtube-nocookie.com https://youtube-nocookie.com https://player.vimeo.com; "
        + "base-uri 'none'; form-action 'none'; object-src 'none'\">"
        + "<style>html{overflow-y:auto;overflow-x:hidden;scrollbar-width:thin;scrollbar-color:" + Theme.hover + " transparent}"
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
        + "</style></head><body><article id='portal-description'>" + (project ? project.description : "") + "</article></body></html>"

    Accessible.role: Accessible.Document
    Accessible.name: qsTr("Description")

    // Waiting for the page to arrive.
    Column {
        visible: desc.project === null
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

    WebEngineView {
        id: browser
        objectName: "projectDescriptionBrowser"
        x: desc.gutter
        width: desc.mainWidth
        height: desc.height
        visible: desc.project !== null
        activeFocusOnTab: true
        property string html: desc.documentHtml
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
            sourceCode: "const article = document.getElementById('portal-description'); if(article) {"
                + "const fit = img => { if (img.naturalWidth > 0 && img.getBoundingClientRect().width > img.naturalWidth) { img.style.width = img.naturalWidth + 'px'; img.style.height = 'auto'; } };"
                + "article.querySelectorAll('img').forEach(img => { if (img.complete) fit(img); else img.addEventListener('load', () => fit(img)); });"
                + "article.addEventListener('click', event => { const img = event.target.closest('img');"
                + "if(img && !img.closest('a')) { event.preventDefault(); document.title = 'portal-image:' + img.currentSrc; } }); }"
        }]
        settings.localContentCanAccessFileUrls: false
        settings.localContentCanAccessRemoteUrls: false
        settings.javascriptCanAccessClipboard: false
        settings.javascriptCanOpenWindows: false
        settings.localStorageEnabled: false
        settings.pluginsEnabled: false
        settings.navigateOnDropEnabled: false
        settings.showScrollBars: true
        settings.playbackRequiresUserGesture: true
        settings.focusOnNavigationEnabled: false
        settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes

        function loadDescription() {
            if (desc.project)
                loadHtml(html, desc.hit && desc.hit.source === "curseforge" ? "https://www.curseforge.com/" : "https://modrinth.com/")
        }
        onHtmlChanged: loadDescription()
        Component.onCompleted: loadDescription()
        onTitleChanged: {
            if (title.startsWith("portal-image:"))
                desc.imageClicked(title.slice(13))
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
    FocusRing {
        anchors.fill: undefined
        x: browser.x - 4
        width: browser.width + 8
        height: browser.height
        ringRadius: Theme.radiusLg
        visible: browser.activeFocus
    }

    // The facts scroll on their own when the window is short.
    Flickable {
        id: sideView
        visible: desc.showSide
        x: Math.max(desc.gutter + desc.mainWidth + 28, desc.width - desc.gutter - desc.sideWidth)
        width: desc.sideWidth
        height: desc.height
        contentWidth: width
        contentHeight: side.height + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        SmoothWheel {
            flickable: sideView
        }

        DiscoverProjectSide {
            id: side
            y: 4
            width: desc.sideWidth
            hit: desc.hit
            project: desc.project
            contextId: desc.contextId
            onProjectRequested: id => desc.projectRequested(id)
        }
    }
}
