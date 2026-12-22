import QtQuick
import "../../people"

// Who wrote a review: the person card of the whole launcher, with what they are to the reader in its line.
PersonCard {
    property var by: ({})
    property string about: ""

    readonly property string bond: by.relation === "friend" ? qsTr("Friend") : by.follows === true ? qsTr("Following") : by.relation === "self" ? qsTr("You") : ""

    uuid: by.id || ""
    name: by.name || ""
    badges: by.badges || []
    line: bond !== "" && about !== "" ? qsTr("%1. %2").arg(bond).arg(about) : bond || about
    opens: uuid !== ""
}
