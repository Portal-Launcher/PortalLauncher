import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// Sharing an instance, start to finish, in one place. For an instance that
// is not shared yet it walks through three steps: what gets shared, the
// upload, and inviting people. For one that is, it is where you manage it.
Dialog {
    id: dialog

    property var instance: null
    // pick, review, upload, invite, manage, choose, stop
    property string view: "pick"
    property string tab: "update"
    property var manifest: null

    // Looked up again whenever the packs change: an upload that finishes makes one.
    readonly property var pack: Sharing.packs.length >= 0 && instance ? Sharing.packFor(instance) : null
    readonly property var job: Sharing.job
    readonly property bool stepping: view === "review" || view === "upload" || view === "invite"
    readonly property string shortName: instance ? Social.clip(instance.name, 44) : ""
    readonly property real room: parent ? parent.height - 48 - 140 : 480
    readonly property real wanted: view === "stop" ? 250 : view === "upload" ? 470 : view === "invite" ? 420 : view === "pick" ? 460 : 620
    readonly property real bodyHeight: Math.max(250, Math.min(wanted, room))

    signal navigate(string page, var args)

    // Opens for an instance, or with none to ask which one.
    function show(target, wantedTab) {
        instance = target || null
        if (!instance) {
            view = "pick"
        } else if (Sharing.packFor(instance)) {
            const p = Sharing.packFor(instance)
            tab = wantedTab ? wantedTab : p.changeCount > 0 ? "update" : p.members.length <= 1 ? "invite" : "members"
            view = "manage"
        } else if (job.instanceId === instance.instanceId && (job.active || job.phase === "failed")) {
            view = "upload"
        } else {
            manifest = Sharing.manifest(instance)
            manifest.filter = "mods"
            manifest.search = ""
            view = "review"
        }
        if (!opened)
            open()
    }

    function begin() {
        Sharing.start(instance)
        // There is one upload at a time; another instance's stays its own.
        if (job.instanceId === instance.instanceId && (job.active || job.phase === "failed"))
            view = "upload"
        else if (job.active)
            App.toast("info", qsTr("Another instance is still uploading"), qsTr("Share this one when that upload is done."))
    }

    width: Math.min(760, roomWide - 48)
    title: view === "pick" ? qsTr("Share an instance")
         : view === "stop" ? qsTr("Stop sharing %1?").arg(shortName)
         : view === "manage" || view === "choose" ? shortName
         : qsTr("Share %1").arg(shortName)
    subtitle: view === "pick" ? qsTr("Friends get the same Minecraft version, mods and settings, and your changes after that.")
            : view === "review" ? qsTr("Friends get this instance, and every update you push later. It works for friends on the Modrinth App too.")
            : view === "choose" ? qsTr("Choose which mods friends get, and which they can turn off.")
            : view === "upload" ? qsTr("Sending the list of mods, and the files that are not on Modrinth.")
            : view === "invite" ? qsTr("Shared. Send the link, or invite friends from here.")
            : view === "stop" ? qsTr("This cannot be undone. Sharing it again later means uploading it as a new pack and inviting everyone again.")
            : !pack ? ""
            : !pack.membersKnown ? (pack.lastPush > 0 ? qsTr("Version %1, pushed %2.").arg(pack.version).arg(Social.ago(pack.lastPush)) : qsTr("Version %1.").arg(pack.version))
            : pack.members.length <= 1 ? (pack.lastPush > 0 ? qsTr("Nobody has joined yet. Version %1, pushed %2.").arg(pack.version).arg(Social.ago(pack.lastPush)) : qsTr("Nobody has joined yet. Version %1.").arg(pack.version))
            : pack.lastPush > 0 ? qsTr("Shared with %1. Version %2, pushed %3.").arg(qsTr("%Ln people", "", pack.members.length - 1)).arg(pack.version).arg(Social.ago(pack.lastPush))
            : qsTr("Shared with %1. Version %2.").arg(qsTr("%Ln people", "", pack.members.length - 1)).arg(pack.version)

    onViewChanged: swap.restart()
    onTabChanged: if (manageLoader.item) manageLoader.item.tab = tab
    // Unload the views, so the next time starts clean.
    onClosed: view = ""
    onOpened: {
        if (view === "pick" && pickLoader.item)
            pickLoader.item.focusFirst()
    }

    Connections {
        target: Sharing.job
        function onPhaseChanged() {
            if (!dialog.instance || dialog.job.instanceId !== dialog.instance.instanceId)
                return
            if (dialog.job.phase === "done" && dialog.view === "upload")
                dialog.view = "invite"
            else if (dialog.job.phase === "cancelled" && dialog.view === "upload")
                dialog.show(dialog.instance, "")
        }
    }

    Item {
        id: box
        width: parent.width
        height: dialog.bodyHeight

        // Enter presses the button that has focus, like any dialog.
        Keys.onPressed: event => {
            if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter)
                return
            const item = box.Window.activeFocusItem
            if (item && typeof item.click === "function" && item.enabled) {
                item.click()
                event.accepted = true
            }
        }

        ParallelAnimation {
            id: swap
            NumberAnimation { target: stage; property: "opacity"; from: 0; to: 1; duration: Theme.normal }
            NumberAnimation { target: stage; property: "anchors.topMargin"; from: 8; to: 0; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }

        Item {
            id: stage
            anchors.top: parent.top
            width: parent.width
            height: parent.height

            ShareStepsBar {
                id: steps
                visible: dialog.stepping
                step: dialog.view === "review" ? 0 : dialog.view === "upload" ? 1 : 2
            }

            Item {
                id: area
                anchors.top: dialog.stepping ? steps.bottom : parent.top
                anchors.topMargin: dialog.stepping ? 18 : 0
                anchors.bottom: parent.bottom
                width: parent.width

                Loader {
                    id: pickLoader
                    anchors.fill: parent
                    // Only while the dialog shows: the list goes through the whole library, and
                    // a closed dialog redoing that on every change was part of what a delete cost.
                    active: dialog.view === "pick" && dialog.visible
                    sourceComponent: SharePickStep {
                        onPicked: instance => dialog.show(instance, "")
                    }
                    onLoaded: if (dialog.opened) item.focusFirst()
                }
                Loader {
                    anchors.fill: parent
                    active: dialog.view === "review"
                    sourceComponent: ShareReviewStep {
                        manifest: dialog.manifest
                        onCancelled: dialog.close()
                        onConfirmed: dialog.begin()
                    }
                }
                Loader {
                    anchors.fill: parent
                    active: dialog.view === "upload"
                    sourceComponent: ShareUploadStep {
                        onCancelled: Sharing.cancel()
                    }
                }
                Loader {
                    anchors.fill: parent
                    active: dialog.view === "invite" && dialog.pack !== null
                    sourceComponent: Item {
                        ShareInvitePane {
                            anchors.top: parent.top
                            anchors.bottom: inviteFooter.top
                            anchors.bottomMargin: 16
                            width: parent.width
                            pack: dialog.pack
                        }
                        Item {
                            id: inviteFooter
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: Theme.controlHeight

                            Label {
                                anchors.left: parent.left
                                anchors.right: doneButton.left
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("You can come back to this from the instance or the Friends page.")
                                role: "small"
                                color: Theme.textMuted
                            }
                            Button {
                                id: doneButton
                                objectName: "shareDone"
                                anchors.right: parent.right
                                text: qsTr("Done")
                                onClicked: dialog.close()
                            }
                        }
                    }
                }
                Loader {
                    id: manageLoader
                    anchors.fill: parent
                    active: dialog.view === "manage" && dialog.pack !== null
                    onLoaded: item.tab = dialog.tab
                    sourceComponent: ShareManageView {
                        pack: dialog.pack
                        onTabChanged: dialog.tab = tab
                        onStopRequested: dialog.view = "stop"
                        onChooseRequested: {
                            dialog.manifest = Sharing.choices(dialog.instance)
                            dialog.manifest.filter = "mods"
                            dialog.manifest.search = ""
                            dialog.view = "choose"
                        }
                        onFinished: dialog.close()
                        onInstanceRequested: {
                            const id = dialog.instance.instanceId
                            dialog.close()
                            dialog.navigate("instance", { id: id })
                        }
                    }
                }
                Loader {
                    anchors.fill: parent
                    active: dialog.view === "choose" && dialog.pack !== null
                    sourceComponent: ShareReviewStep {
                        manifest: dialog.manifest
                        members: dialog.pack ? Math.max(0, dialog.pack.members.length - 1) : 0
                        editing: true
                        onCancelled: dialog.view = "manage"
                        onConfirmed: {
                            Sharing.pushChoices(dialog.pack)
                            dialog.tab = "update"
                            dialog.view = "manage"
                        }
                    }
                }
                Loader {
                    anchors.fill: parent
                    active: dialog.view === "stop" && dialog.pack !== null
                    sourceComponent: Item {
                        Column {
                            width: parent.width
                            spacing: 4

                            Repeater {
                                model: [
                                    { icon: "check", good: true, text: qsTr("Members keep their copy, with their worlds and settings.") },
                                    { icon: "check", good: true, text: qsTr("Your own instance does not change.") },
                                    { icon: "x", good: false, text: qsTr("Members stop getting your updates. For them it becomes an ordinary instance.") },
                                    { icon: "x", good: false, text: qsTr("The invite link and any invites still waiting stop working.") }
                                ]

                                Item {
                                    id: fact

                                    required property var modelData

                                    width: parent.width
                                    height: 36

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 22
                                        height: 22
                                        radius: 7
                                        color: Theme.alpha(fact.modelData.good ? Theme.positive : Theme.danger, 0.13)

                                        Icon {
                                            anchors.centerIn: parent
                                            name: fact.modelData.icon
                                            size: 13
                                            color: fact.modelData.good ? Theme.positive : Theme.danger
                                        }
                                    }
                                    Label {
                                        x: 34
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 34
                                        text: fact.modelData.text
                                        wrapMode: Text.WordWrap
                                        elide: Text.ElideNone
                                    }
                                }
                            }
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            spacing: 8

                            Button {
                                objectName: "shareKeep"
                                text: qsTr("Keep sharing")
                                onClicked: dialog.view = "manage"
                            }
                            Button {
                                objectName: "shareStopConfirm"
                                variant: "danger"
                                iconName: "circle-x"
                                text: qsTr("Stop sharing")
                                onClicked: {
                                    const name = dialog.instance.name
                                    Sharing.stop(dialog.pack)
                                    dialog.close()
                                    App.toast("info", qsTr("Stopped sharing %1").arg(name), qsTr("Members keep their copy. It no longer updates."))
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
