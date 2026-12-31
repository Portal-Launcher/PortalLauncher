import QtQuick
import Portal.Backend

// The description of the project on the sheet. Made once and kept: a new
// project hands the same browser new text. WebEngine is available on the
// desktop toolchains used for releases; MinGW builds can still show the
// description with Qt's text renderer.
Loader {
    id: view
    property Item host: null
    property var hit: null
    property var project: null
    // Where the description itself stands: "loading", "ready" or "error", and the kind of failure.
    property string partState: "loading"
    property string problem: ""
    property int gutter: 28
    signal imageClicked(string url)
    signal retryRequested()
    // The text of a project is on screen.
    signal shown()

    // Browsing the catalog doesn't need a browser process. Keep it once a project opens.
    active: false
    onHitChanged: if (hit) active = true
    Component.onCompleted: {
        if (hit)
            active = true
        if (Settings.has.webPages === false) {
            source = "DiscoverPlainDescription.qml"
            return
        }
        const browser = Qt.createComponent("DiscoverWebDescription.qml")
        if (browser.status === Component.Ready)
            sourceComponent = browser
        else {
            console.warn(browser.errorString())
            source = "DiscoverPlainDescription.qml"
        }
    }
    onLoaded: {
        item.host = Qt.binding(() => view.host)
        item.hit = Qt.binding(() => view.hit)
        item.project = Qt.binding(() => view.project)
        item.partState = Qt.binding(() => view.partState)
        item.problem = Qt.binding(() => view.problem)
        item.gutter = Qt.binding(() => view.gutter)
        item.imageClicked.connect(url => view.imageClicked(url))
        item.retryRequested.connect(() => view.retryRequested())
        item.shown.connect(() => view.shown())
    }
}
