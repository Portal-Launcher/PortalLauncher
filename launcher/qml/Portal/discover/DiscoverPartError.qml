import QtQuick
import Portal

// One part of a project page that could not be loaded, said where the part
// would have been. The rest of the page stands.
Row {
    id: note

    // What could not be loaded, as a sentence.
    property string title
    // "rateLimited", "server" or "offline".
    property string problem: ""
    // What the site itself has to say about it, in place of the words for the problem.
    property string said: ""

    signal retryRequested()

    spacing: 10
    height: 34

    Accessible.role: Accessible.AlertMessage
    Accessible.name: title

    Icon {
        anchors.verticalCenter: parent.verticalCenter
        name: note.problem === "rateLimited" ? "hourglass" : note.problem === "server" ? "server-crash" : "wifi-off"
        size: 16
        color: Theme.warning
    }
    Label {
        anchors.verticalCenter: parent.verticalCenter
        text: note.title + " " + (note.said !== "" ? note.said : note.problem === "rateLimited" ? qsTr("The site asked us to slow down.")
            : note.problem === "server" ? qsTr("The site answered with an error.") : qsTr("Check your connection."))
        color: Theme.textMuted
    }
    Button {
        objectName: "partRetry"
        anchors.verticalCenter: parent.verticalCenter
        size: "sm"
        variant: "secondary"
        iconName: "refresh-cw"
        text: qsTr("Try again")
        onClicked: note.retryRequested()
    }
}
