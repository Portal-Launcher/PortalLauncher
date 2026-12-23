import QtQuick
import Portal
import Portal.Backend

// Follow, or Following: for a creator, wherever their name is.
Button {
    id: follow

    // { key, name, face }
    property var creator: null
    readonly property bool on: creator !== null && Creators.revision >= 0 && Creators.follows(creator.key)

    variant: "secondary"
    iconName: on ? "check" : "plus"
    text: on ? qsTr("Following") : qsTr("Follow")
    tip: on ? "" : qsTr("New releases show up here and in your notifications. Only you can see who you follow.")
    Accessible.name: creator ? (on ? qsTr("Following %1").arg(creator.name) : qsTr("Follow %1").arg(creator.name)) : ""
    onClicked: Creators.toggle(creator)
}
