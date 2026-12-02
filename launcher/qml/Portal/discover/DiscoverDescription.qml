import QtQuick

// WebEngine is available on the desktop toolchains used for releases. MinGW
// builds can still show the description with Qt's text renderer.
Loader {
    id: view
    property var hit: null
    property var project: null
    property int gutter: 28
    signal imageClicked(string url)

    Component.onCompleted: {
        const browser = Qt.createComponent("DiscoverWebDescription.qml")
        if (browser.status === Component.Ready)
            sourceComponent = browser
        else {
            console.warn(browser.errorString())
            source = "DiscoverPlainDescription.qml"
        }
    }
    onLoaded: {
        item.hit = Qt.binding(() => view.hit)
        item.project = Qt.binding(() => view.project)
        item.gutter = Qt.binding(() => view.gutter)
        item.imageClicked.connect(url => view.imageClicked(url))
    }
}
