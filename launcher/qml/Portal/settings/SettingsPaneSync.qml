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
        let best = null
        for (const inst of Library.all) {
            if (inst.lastPlayed > 0 && (!best || inst.lastPlayed > best.lastPlayed))
                best = inst
        }
        return best ?? (Library.count > 0 ? Library.all[0] : null)
    }

    readonly property var categories: [
        { key: "controls", icon: "gamepad-2", title: qsTr("Controls and keybinds"), detail: qsTr("Key bindings, mouse sensitivity, and how sprint and sneak behave. Keys added by a mod come along wherever that mod is installed."), words: "keys keyboard mouse bindings hotkeys" },
        { key: "video", icon: "monitor", title: qsTr("Video settings"), detail: qsTr("Field of view, render distance, graphics quality, brightness and interface size."), words: "fov graphics render distance gui scale vsync fps" },
        { key: "audio", icon: "volume-2", title: qsTr("Audio and music volumes"), detail: qsTr("Every volume slider, from master and music down to footsteps."), words: "sound volume music" },
        { key: "accessibility", icon: "accessibility", title: qsTr("Accessibility and language"), detail: qsTr("Game language, subtitles, screen shake and the other comfort options."), words: "subtitles narrator language effects" },
        { key: "chat", icon: "message-square", title: qsTr("Chat and multiplayer"), detail: qsTr("Chat size and opacity, link warnings, and whose messages you see."), words: "chat messages multiplayer" },
        { key: "servers", icon: "server", title: qsTr("Server list"), detail: qsTr("The servers in your multiplayer menu, in the same order everywhere."), words: "servers multiplayer ip address servers.dat" },
        { key: "resourcePacks", icon: "layers", title: qsTr("Resource pack order"), detail: qsTr("Which packs are switched on and how they stack. A pack an instance does not have is skipped there."), words: "texture packs resource packs order" },
        { key: "shaders", icon: "sparkles", title: qsTr("Shader settings"), detail: qsTr("The chosen shader pack and its options, for instances that have a shader mod."), words: "shaders iris oculus optifine shaderpack" }
    ]

    Connections {
        target: SettingsSync
        function onSynced(changes, instances) {
            const latest = SettingsSync.history[0].syncId
            SettingsUi.offerUndo(qsTr("Copied %1 to %2").arg(Format.count(changes, qsTr("1 setting"), qsTr("%1 settings"))).arg(Format.count(instances, qsTr("1 instance"), qsTr("%1 instances"))),
                                 () => SettingsSync.undo(latest))
        }
        function onUndone(syncId) {
            App.toast("success", qsTr("Sync undone"), qsTr("Each instance has the settings it had before."))
        }
    }

    SettingsSyncReview {
        id: review
    }

    // First time, or switched off: what sync is and one button to start it.
    SettingsGroup {
        SettingRow {
            present: !pane.on
            label: qsTr("Set up your game once")
            description: Library.count < 2 ? qsTr("Sync needs at least two instances. Once you have them, pick the one whose settings you like and Portal copies them to the rest.")
                                           : qsTr("Pick the instance whose settings you like. Portal copies the kinds of settings you choose to your other instances, then keeps them in step whenever you change something in the game.")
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

                    Row {
                        id: startRow
                        y: 6
                        spacing: 10

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Start from")
                            role: "strong"
                        }
                        Select {
                            id: startPicker
                            objectName: "syncStartFrom"
                            width: Math.min(280, pane.width - 300)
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
        title: qsTr("What to sync")
        caption: qsTr("Portal only copies the kinds of settings switched on here. World saves, mods and anything else are never touched.")

        Repeater {
            model: pane.categories

            SettingsToggleRow {
                required property var modelData

                present: pane.on
                label: modelData.title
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
            description: SettingsSync.scope === "all" ? qsTr("All %1, and new ones as you make them.").arg(Format.count(Library.count, qsTr("1 instance"), qsTr("%1 instances")))
                                                      : qsTr("%1 of %2. Untick an instance to leave it out; it keeps the settings it has.").arg(SettingsSync.memberCount).arg(Format.count(Library.count, qsTr("1 instance"), qsTr("%1 instances")))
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
                    currentIndex: Library.all.findIndex(i => i.instanceId === SettingsSync.fixedSource)
                    Accessible.name: qsTr("Instance to always copy from")
                    onActivated: index => {
                        SettingsSync.fixedSource = Library.all[index].instanceId
                        currentIndex = Qt.binding(() => Library.all.findIndex(i => i.instanceId === SettingsSync.fixedSource))
                    }
                }
            }
        }

        SettingsToggleRow {
            present: pane.on
            label: qsTr("Sync on its own")
            description: qsTr("When you close the game, Portal copies what you changed to the other instances. Turn this off to sync only when you press Sync now.")
            keywords: "sync automatic automatically background manual"
            store: SettingsSync
            settingKey: "automatic"
        }
    }

    SettingsGroup {
        title: qsTr("History")
        caption: qsTr("Portal keeps the replaced files from each sync for 30 days. Undo puts them back.")

        Repeater {
            model: SettingsSync.history.slice(0, pane.historyShown)

            SettingRow {
                id: entry

                required property var modelData
                required property int index

                label: SettingsText.when(modelData.at)
                description: qsTr("%1 in %2, copied from %3").arg(Format.count(modelData.changes, qsTr("1 setting"), qsTr("%1 settings"))).arg(Format.count(modelData.instances, qsTr("1 instance"), qsTr("%1 instances"))).arg(modelData.source)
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
            label: qsTr("%1 older").arg(Format.count(SettingsSync.history.length - pane.historyShown, qsTr("1 sync"), qsTr("%1 syncs")))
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
