import QtQuick
import Portal

// What the instance page shows for an instance that is not there: it was
// deleted, or moved out of the instances folder. A way back is always offered.
Rectangle {
    id: gone

    property bool shown: false
    property bool canGoBack: false

    signal libraryRequested()
    signal backRequested()

    visible: shown
    enabled: shown
    color: Theme.window
    // Over the page's own top border and the corner it is tucked under.
    z: 10

    function takeFocus() {
        toLibrary.forceActiveFocus()
    }

    onShownChanged: if (shown) takeFocus()

    // Nothing behind it can be reached while it is up.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
    }

    EmptyState {
        anchors.fill: parent
        iconName: "ghost"
        title: qsTr("This instance is gone")
        detail: qsTr("It may have been deleted, or moved out of the instances folder. Nothing in your library points to it any more.")

        Button {
            id: toLibrary
            objectName: "missingLibrary"
            variant: "primary"
            iconName: "library-big"
            text: qsTr("Back to the library")
            onClicked: gone.libraryRequested()
        }
        Button {
            visible: gone.canGoBack
            iconName: "arrow-left"
            text: qsTr("Go back")
            onClicked: gone.backRequested()
        }
    }
}
