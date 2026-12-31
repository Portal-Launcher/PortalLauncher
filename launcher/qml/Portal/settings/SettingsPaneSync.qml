import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("Sync")
    intro: qsTr("Minecraft keeps its own settings separately in every instance. Sync keeps them the same everywhere, so you set up your keys and video options once.")

    readonly property bool on: SettingsSync.enabled
    property int historyShown: 4
    property string startFrom: ""
    readonly property var startInstance: {
        const picked = startFrom.length > 0 ? Library.byId(startFrom) : null
        if (picked)
            return picked
        // Asked of the library as a whole, so the answer does not hang on a signal of every instance.
        return Library.revision >= 0 ? Library.lastPlayedItem() : null
    }

    Connections {
        target: SettingsSync
        function onSynced(changes, instances) {
            const latest = SettingsSync.history[0].syncId
            SettingsUi.offerUndo(qsTr("Copied %1 to %2").arg(qsTr("%Ln settings", "", changes)).arg(qsTr("%Ln instances", "", instances)),
                                 () => SettingsSync.undo(latest))
        }
        function onUndone(syncId) {
            App.toast("success", qsTr("Sync undone"), qsTr("Each instance has the settings it had before."))
        }
    }

    // The review dialog is built the first time it is asked for.
    Loader {
        id: review

        function open() {
            active = true
            item.open()
        }

        active: false
        source: active ? "SettingsSyncReview.qml" : ""
    }

    // Looks through what the other PC has, or takes it at once when nothing here would look different.
    function startFromOtherPc() {
        const asks = OptionsFollow.changes > 0
        if (SettingsSync.enableFromAccount() && asks)
            review.open()
    }

    // First time, or switched off: what sync is and one button to start it.
    SettingsGroup {
        title: qsTr("Between your instances")

        SettingRow {
            present: !pane.on
            label: qsTr("Set up your game once")
            description: Library.count < 2 ? qsTr("Sync needs at least two instances. Once you have them, pick the one whose settings you like and Portal copies them to the rest.")
                                           : qsTr("Pick the instance whose settings you like. Portal copies the kinds of settings you choose to your other instances, and copies them again whenever you change something in the game.")
            keywords: "sync settings options.txt keybinds controls video copy same everywhere turn on enable"
            iconName: "refresh-cw"

            below: [
                Column {
                    width: parent.width
                    spacing: 9

                    Repeater {
                        model: [
                            { icon: "list-checks", text: qsTr("Before anything is copied you see every change, and can skip any of them.") },
                            { icon: "archive-restore", text: qsTr("The files being replaced are backed up first, so every sync can be undone.") },
                            { icon: "split", text: qsTr("Any instance can be left out and keep its own settings.") }
                        ]

                        Item {
                            required property var modelData

                            width: parent.width
                            height: promise.height

                            Icon {
                                y: 1
                                name: parent.modelData.icon
                                size: 15
                                color: Theme.accentText
                            }
                            Label {
                                id: promise
                                x: 26
                                width: parent.width - x
                                text: parent.modelData.text
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                lineHeight: 1.3
                            }
                        }
                    }
                },
                Item {
                    width: parent.width
                    height: startRow.height + 6

                    // The choice gives way to the words beside it; where even that is not enough, the button goes below.
                    Flow {
                        id: startRow
                        y: 6
                        width: parent.width
                        spacing: 10

                        Label {
                            id: startWord
                            height: Theme.controlHeight
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("Start from")
                            role: "strong"
                        }
                        Select {
                            id: startPicker
                            objectName: "syncStartFrom"
                            width: Math.max(150, Math.min(280, startRow.width - startWord.width - startButton.width - 21))
                            popupWidth: 340
                            enabled: Library.count > 1
                            searchable: Library.count > 8
                            searchPlaceholder: qsTr("Search instances")
                            model: Library.all
                            textRole: "name"
                            currentIndex: pane.startInstance ? Library.all.indexOf(pane.startInstance) : -1
                            Accessible.name: qsTr("Instance to start from")
                            onActivated: index => {
                                pane.startFrom = Library.all[index].instanceId
                                currentIndex = Qt.binding(() => pane.startInstance ? Library.all.indexOf(pane.startInstance) : -1)
                            }
                        }
                        Button {
                            id: startButton
                            objectName: "syncTurnOn"
                            variant: "primary"
                            enabled: Library.count > 1 && pane.startInstance !== null
                            text: qsTr("Turn on sync")
                            onClicked: {
                                SettingsSync.enable(pane.startInstance.instanceId)
                                review.open()
                            }
                        }
                    }
                }
            ]
        }
    }

    SettingsSyncStatus {
        visible: pane.on && !SettingsUi.filtering
        onReviewRequested: review.open()
    }

    SettingsGroup {
        id: otherPcs

        readonly property string stand: OptionsFollow.state
        readonly property string changesText: qsTr("%1 in %2").arg(qsTr("%Ln settings", "", OptionsFollow.changes)).arg(qsTr("%Ln instances", "", OptionsFollow.instances))
        readonly property bool shows: stand !== "none" && (pane.on || stand === "elsewhere" || stand === "looking")

        title: qsTr("On your other PCs")
        caption: qsTr("Keys, sound, language and chat go with your Portal account. Video settings stay with each PC.")

        SettingRow {
            objectName: "syncOtherPcs"
            present: otherPcs.shows
            iconName: "monitor"
            searchName: qsTr("Game settings on your other PCs")
            answers: qsTr("same keybinds on my laptop; copy minecraft settings to another pc; controls on both computers")
            keywords: "sync other pc computer laptop account keys keybinds sound language chat options"
            label: {
                switch (otherPcs.stand) {
                case "elsewhere": return qsTr("Use the settings from your other PC")
                case "offer": return qsTr("Your other PC has different settings")
                case "looking": return qsTr("Comparing with your other PC")
                case "chosen": return qsTr("Look through the settings from your other PC")
                case "source": return qsTr("Nothing comes in from your other PCs")
                case "other": return qsTr("These settings go with another Minecraft account")
                case "same": return qsTr("The same on your other PCs")
                }
                return qsTr("Ready for your other PCs")
            }
            description: {
                switch (otherPcs.stand) {
                case "elsewhere": return OptionsFollow.changes > 0 ? qsTr("Sync is on there. Here it would change %1. You see each one first and can skip any of them.").arg(otherPcs.changesText)
                                                                   : qsTr("Sync is on there, and nothing on this PC would change now. From then on both stay the same.")
                case "offer": return qsTr("They would change %1 here. Look through them first, or keep what this PC has. Whatever you change after that goes to both.").arg(otherPcs.changesText)
                case "looking": return qsTr("Reading the settings of your instances.")
                case "chosen": return qsTr("Nothing is copied until you have.")
                case "source": return qsTr("Settings always come from one instance here. What you change in it still goes to your other PCs. To take changes from them too, choose The instance played last.")
                case "other": return qsTr("Another account on this PC keeps them. With this one they would go to its other PCs instead.")
                case "same": return OptionsFollow.offline ? qsTr("You are not connected. What you change goes to your other PCs later.")
                                                          : qsTr("What you change in the game on one PC is there on the next, when you start the game.")
                }
                return qsTr("Sign in on another PC, turn on sync there, and it can start with these settings.")
            }

            Spinner {
                visible: otherPcs.stand === "looking"
                running: visible
                anchors.verticalCenter: parent.verticalCenter
                size: 16
                color: Theme.accentText
            }
            Button {
                objectName: "syncKeepMine"
                visible: otherPcs.stand === "offer" || otherPcs.stand === "chosen"
                enabled: SettingsSync.state !== "syncing"
                text: qsTr("Keep this PC's")
                onClicked: OptionsFollow.keepMine()
            }
            Button {
                objectName: "syncFromOtherPc"
                visible: otherPcs.stand === "offer" || otherPcs.stand === "elsewhere" || otherPcs.stand === "chosen"
                enabled: SettingsSync.state !== "syncing"
                variant: "primary"
                text: otherPcs.stand === "elsewhere" && OptionsFollow.changes === 0 ? qsTr("Use them here") : qsTr("Review changes")
                onClicked: {
                    if (otherPcs.stand === "chosen")
                        review.open()
                    else
                        pane.startFromOtherPc()
                }
            }
            Button {
                objectName: "syncThisAccount"
                visible: otherPcs.stand === "other"
                text: qsTr("Use this account")
                onClicked: OptionsFollow.useThisAccount()
            }
        }

        SettingsToggleRow {
            present: pane.on && otherPcs.stand !== "none"
            label: qsTr("Your server list too")
            description: qsTr("Servers you add on one PC are added on the other. None is taken off there, and servers you keep private stay on this PC. Turn it off and the list is removed from your account.")
            keywords: "sync servers multiplayer list other pc account address"
            iconName: "server"
            switchName: "syncServersWithAccount"
            checked: OptionsFollow.servers
            onFlipped: on => OptionsFollow.servers = on
        }
    }

    SettingsGroup {
        title: qsTr("What to sync")
        caption: qsTr("Portal only copies the kinds of settings switched on here. World saves, mods and anything else are never touched.")

        Repeater {
            model: SettingsSync.categories

            SettingsToggleRow {
                required property var modelData

                quiet: true
                present: pane.on
                label: modelData.title
                searchName: qsTr("What to sync")
                description: modelData.detail
                keywords: "sync " + modelData.words
                iconName: modelData.icon
                store: SettingsSync
                settingKey: modelData.key
                switchName: "syncCategory-" + modelData.key
            }
        }
    }

    SettingsGroup {
        title: qsTr("Where it applies")

        SettingsChoiceRow {
            present: pane.on
            label: qsTr("Instances that take part")
            description: SettingsSync.scope === "all" ? qsTr("All %1, and new ones as you make them.").arg(qsTr("%Ln instances", "", Library.count))
                                                      : qsTr("%1 of %2. Untick an instance to leave it out; it keeps the settings it has.").arg(SettingsSync.memberCount).arg(qsTr("%Ln instances", "", Library.count))
            keywords: "sync instances scope opt out exclude leave out choose"
            choiceName: "syncScope"
            value: SettingsSync.scope
            options: [
                { value: "all", label: qsTr("All instances") },
                { value: "chosen", label: qsTr("Only the ones I choose") }
            ]
            onPicked: v => SettingsSync.setScope(v)

            below: SettingsInstanceChecklist {
                visible: SettingsSync.scope === "chosen"
            }
        }
    }

    SettingsGroup {
        title: qsTr("When instances disagree")

        SettingsChoiceRow {
            id: ruleRow
            present: pane.on
            label: qsTr("Whose settings win")
            description: SettingsSync.rule === "lastPlayed"
                ? (SettingsSync.source ? qsTr("Whatever you changed most recently wins. Right now that is %1.").arg(SettingsSync.source.name) : qsTr("Whatever you changed most recently wins."))
                : qsTr("Settings always come from one instance. Changes you make in any other instance are replaced at the next sync.")
            keywords: "sync conflict source last played wins master copy from"
            choiceName: "syncRule"
            value: SettingsSync.rule
            options: [
                { value: "lastPlayed", label: qsTr("The instance played last") },
                { value: "fixed", label: qsTr("Always one instance") }
            ]
            onPicked: v => {
                if (v === "fixed" && SettingsSync.fixedSource.length === 0 && SettingsSync.source)
                    SettingsSync.fixedSource = SettingsSync.source.instanceId
                SettingsSync.rule = v
            }

            below: Row {
                visible: SettingsSync.rule === "fixed"
                spacing: 10

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Always copy from")
                }
                Select {
                    objectName: "syncFixedSource"
                    width: Math.min(280, pane.width - 220)
                    popupWidth: 340
                    searchable: Library.count > 8
                    searchPlaceholder: qsTr("Search instances")
                    model: Library.all
                    textRole: "name"
                    currentIndex: Library.all.indexOf(Library.byId(SettingsSync.fixedSource))
                    Accessible.name: qsTr("Instance to always copy from")
                    onActivated: index => {
                        SettingsSync.fixedSource = Library.all[index].instanceId
                        currentIndex = Qt.binding(() => Library.all.indexOf(Library.byId(SettingsSync.fixedSource)))
                    }
                }
            }
        }

        SettingsToggleRow {
            present: pane.on
            label: qsTr("Sync automatically")
            description: qsTr("When you close the game, Portal copies what you changed to the other instances. Turn this off to sync only when you press Sync now.")
            keywords: "sync automatic automatically background manual"
            store: SettingsSync
            settingKey: "automatic"
        }
    }

    SettingsGroup {
        title: qsTr("History")
        caption: qsTr("Portal keeps the replaced files of recent syncs in each instance's own backups folder. Undo puts them back.")

        Repeater {
            model: SettingsSync.history.slice(0, pane.historyShown)

            SettingRow {
                id: entry

                required property var modelData
                required property int index

                label: SettingsText.when(modelData.at)
                searchName: qsTr("Sync history")
                description: qsTr("%1 in %2, copied from %3").arg(qsTr("%Ln settings", "", modelData.changes)).arg(qsTr("%Ln instances", "", modelData.instances)).arg(modelData.source)
                keywords: "sync history undo restore backup"
                iconName: modelData.undone ? "undo-2" : "history"

                badges: [
                    SettingsTag {
                        visible: entry.modelData.first
                        text: qsTr("First sync")
                    },
                    SettingsTag {
                        visible: entry.modelData.automatic
                        text: qsTr("Automatic")
                    },
                    SettingsTag {
                        visible: entry.modelData.undone
                        text: qsTr("Undone")
                        tone: Theme.warning
                        filled: true
                    }
                ]

                Button {
                    objectName: "syncUndo-" + entry.index
                    visible: entry.modelData.canUndo && !entry.modelData.undone
                    size: "sm"
                    iconName: "undo-2"
                    text: qsTr("Undo")
                    tip: qsTr("Put back the settings from before this sync")
                    onClicked: SettingsSync.undo(entry.modelData.syncId)
                }
                Label {
                    visible: !entry.modelData.canUndo && !entry.modelData.undone
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Backup expired")
                    role: "small"
                    color: Theme.textDim
                }
            }
        }

        SettingRow {
            present: SettingsSync.history.length > pane.historyShown
            label: qsTr("%1 older").arg(qsTr("%Ln syncs", "", SettingsSync.history.length - pane.historyShown))
            searchName: qsTr("Older syncs")
            keywords: "sync history older"
            iconName: "ellipsis"

            Button {
                variant: "ghost"
                size: "sm"
                text: qsTr("Show older")
                onClicked: pane.historyShown += 10
            }
        }
    }

    SettingsGroup {
        SettingRow {
            present: pane.on
            label: qsTr("Turn off sync")
            description: qsTr("Portal stops copying settings. Every instance keeps what it has now, and the history stays so you can still undo.")
            keywords: "sync disable stop off"

            Button {
                objectName: "syncTurnOff"
                text: qsTr("Turn off")
                onClicked: {
                    SettingsSync.disable()
                    SettingsUi.offerUndo(qsTr("Sync is off. Nothing was removed."), () => SettingsSync.enabled = true)
                }
            }
        }
    }
}
