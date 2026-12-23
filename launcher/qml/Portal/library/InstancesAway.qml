import QtQuick
import Portal
import Portal.Backend

// In place of a page that has nothing to show because the folder with the instances is not there: its
// drive is not connected. Nobody is told to start from the beginning then.
EmptyState {
    art: true
    title: qsTr("Your instances cannot be reached")
    detail: qsTr("The instance folder %1 is not there. Is its drive connected?").arg(Library.missingFolder)

    Button {
        objectName: "lookForInstances"
        variant: "primary"
        iconName: "refresh-cw"
        text: qsTr("Look again")
        busy: Library.lookingForFolder
        onClicked: Library.lookForFolder()
    }
}
