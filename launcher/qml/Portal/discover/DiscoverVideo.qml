import QtQuick
import QtWebEngine
import Portal

// A video in the gallery's large view, played by the site it is on or from its file. It is made when the video is shown
// and gone when it is not, so nothing plays on behind it.
WebEngineView {
    id: player

    property var video: null
    property bool autoplay: true
    // The file is in a format this browser does not read.
    signal failed()

    readonly property string document: {
        const safe = address => address.replace(/&/g, "&amp;").replace(/"/g, "&quot;").replace(/</g, "&lt;")
        const style = "<style>html,body{margin:0;height:100%;background:#000;overflow:hidden}iframe,video{width:100%;height:100%;border:0;display:block}</style>"
        const policy = "default-src 'none'; media-src https: http:; style-src 'unsafe-inline'; frame-src https://www.youtube-nocookie.com https://player.vimeo.com"
        const head = "<!doctype html><html><head><meta charset='utf-8'><meta name='referrer' content='strict-origin-when-cross-origin'>"
                     + "<meta http-equiv='Content-Security-Policy' content=\"" + policy + "\">" + style + "</head><body>"
        if (!video)
            return head + "</body></html>"
        if (video.file)
            return head + "<video controls playsinline" + (autoplay ? " autoplay" : "") + " src=\"" + safe(video.play) + "\"></video></body></html>"
        return head + "<iframe sandbox='allow-scripts allow-same-origin allow-presentation' allow='autoplay; encrypted-media; picture-in-picture' "
               + "referrerpolicy='strict-origin-when-cross-origin' src=\"" + safe(video.play) + "?rel=0" + (autoplay ? "&amp;autoplay=1" : "") + "\"></iframe></body></html>"
    }

    Component.onCompleted: loadHtml(document, "https://modrinth.com/")
    onDocumentChanged: loadHtml(document, "https://modrinth.com/")

    backgroundColor: "black"
    userScripts.collection: [{
        name: "video-watch",
        injectionPoint: WebEngineScript.DocumentReady,
        worldId: WebEngineScript.ApplicationWorld,
        runsOnSubFrames: false,
        sourceCode: "const video = document.querySelector('video'); if (video) { const say = () => { document.title = 'portal-failed'; };"
            + "if (video.error) say(); else video.addEventListener('error', say); }"
    }]
    settings.localContentCanAccessFileUrls: false
    settings.localContentCanAccessRemoteUrls: false
    settings.javascriptCanAccessClipboard: false
    settings.javascriptCanOpenWindows: false
    settings.pluginsEnabled: false
    settings.navigateOnDropEnabled: false
    settings.showScrollBars: false
    settings.playbackRequiresUserGesture: false
    settings.focusOnNavigationEnabled: false
    settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes

    onTitleChanged: if (title === "portal-failed") failed()
    onNavigationRequested: request => {
        if (!request.isMainFrame || request.navigationType === WebEngineNavigationRequest.TypedNavigation)
            return
        request.reject()
        if (request.navigationType === WebEngineNavigationRequest.LinkClickedNavigation)
            App.openExternal(request.url.toString())
    }
    onNewWindowRequested: request => App.openExternal(request.requestedUrl.toString())
    onPermissionRequested: permission => permission.deny()
    onFileDialogRequested: request => { request.accepted = true; request.dialogReject() }
    onAuthenticationDialogRequested: request => { request.accepted = true; request.dialogReject() }
    onJavaScriptDialogRequested: request => { request.accepted = true; request.dialogReject() }
    onContextMenuRequested: request => { request.accepted = true }
}
