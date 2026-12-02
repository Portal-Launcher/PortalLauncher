import QtQuick
import QtWebEngine
import Portal
import Portal.Backend

// The description tab: the author's text with its pictures sized to the column,
// and a card of facts beside it (or under it in a narrow window).
Flickable {
    id: desc

    property var hit: null
    property var project: null
    property int gutter: 28

    signal imageClicked(string url)

    readonly property bool sideBySide: width >= 880
    readonly property real sideWidth: 268
    readonly property real columnCap: width >= 1500 ? 840 : 720
    readonly property real mainWidth: sideBySide ? Math.min(columnCap, width - gutter * 2 - sideWidth - 28) : Math.min(columnCap, width - gutter * 2)
    readonly property string documentHtml: "<!doctype html><html><head><meta charset='utf-8'>"
        + "<meta name='referrer' content='strict-origin-when-cross-origin'>"
        + "<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; img-src https: http:; media-src https: http:; "
        + "style-src 'unsafe-inline'; script-src 'none'; frame-src https://www.youtube.com https://youtube.com https://www.youtube-nocookie.com https://youtube-nocookie.com https://player.vimeo.com; "
        + "base-uri 'none'; form-action 'none'; object-src 'none'\">"
        + "<style>html,body{margin:0;padding:0;background:" + Theme.window + ";color:" + Theme.textMuted + ";font:14px/1.6 'Segoe UI',sans-serif;overflow:hidden}"
        + "*{box-sizing:border-box}article{display:flow-root;overflow-wrap:anywhere}"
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

    contentWidth: width
    contentHeight: Math.max(textColumn.y + textColumn.height, sideBySide ? side.y + side.height : 0) + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: 0

    // A tab stop of its own, so the text can be read with the arrow keys even
    // when it holds nothing else to focus.
    activeFocusOnTab: true

    Accessible.role: Accessible.Document
    Accessible.name: qsTr("Description")

    Keys.onPressed: event => scroller.key(event)

    SmoothWheel {
        flickable: desc
    }

    DiscoverFocusScroll {
        id: scroller
        view: desc
    }

    ScrollBar.vertical: ScrollBar {}

    // Parented to the view itself, since anything declared here scrolls with the text.
    FocusRing {
        parent: desc
        anchors.margins: 2
        ringRadius: Theme.radiusLg
        visible: desc.activeFocus
    }

    Column {
        id: textColumn
        x: desc.gutter
        y: 4
        width: desc.mainWidth
        spacing: 6

        // Waiting for the page to arrive.
        Column {
            visible: desc.project === null
            width: parent.width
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
            width: desc.mainWidth
            height: desc.project ? documentHeight : 0
            visible: desc.project !== null
            property real documentHeight: 240
            property string html: desc.documentHtml
            property bool measuring: false
            backgroundColor: Theme.window
            profile: WebEngineProfile { offTheRecord: true }
            userScripts.collection: [{
                name: "description-layout",
                injectionPoint: WebEngineScript.DocumentReady,
                worldId: WebEngineScript.ApplicationWorld,
                runsOnSubFrames: false,
                sourceCode: "const article = document.getElementById('portal-description'); if(article) {"
                    + "new ResizeObserver(() => { document.title = 'portal-height:' + Math.ceil(article.getBoundingClientRect().height); }).observe(article);"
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
            settings.showScrollBars: false
            settings.playbackRequiresUserGesture: true
            settings.focusOnNavigationEnabled: false
            settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes

            function loadDescription() {
                if (desc.project)
                    loadHtml(html, desc.hit && desc.hit.source === "curseforge" ? "https://www.curseforge.com/" : "https://modrinth.com/")
            }
            function measure() {
                if (measuring || loading || !desc.project)
                    return
                measuring = true
                runJavaScript("document.getElementById('portal-description')?.getBoundingClientRect().height || 0", function(size) {
                    if (size > 0)
                        browser.documentHeight = Math.ceil(size) + 2
                    browser.measuring = false
                })
            }
            onHtmlChanged: loadDescription()
            Component.onCompleted: loadDescription()
            onContentsSizeChanged: measure()
            onTitleChanged: {
                if (title.startsWith("portal-height:")) {
                    const size = Number(title.slice(14))
                    if (Number.isFinite(size) && size >= 0)
                        documentHeight = Math.ceil(size) + 2
                } else if (title.startsWith("portal-image:"))
                    desc.imageClicked(title.slice(13))
            }
            onWidthChanged: Qt.callLater(measure)
            onLoadingChanged: info => {
                if (info.status === WebEngineView.LoadSucceededStatus)
                    measure()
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
            MouseArea {
                z: 10
                anchors.fill: parent
                acceptedButtons: Qt.NoButton
                onWheel: wheel => {
                    const delta = wheel.pixelDelta.y || wheel.angleDelta.y / 3
                    desc.contentY = Math.max(0, Math.min(desc.contentHeight - desc.height, desc.contentY - delta))
                    wheel.accepted = true
                }
            }
        }
    }

    DiscoverProjectSide {
        id: side
        x: desc.sideBySide ? desc.gutter + desc.mainWidth + 28 : desc.gutter
        y: desc.sideBySide ? 4 : textColumn.y + textColumn.height + 24
        width: desc.sideBySide ? desc.sideWidth : Math.min(desc.mainWidth, 520)
        hit: desc.hit
        project: desc.project
    }
}
