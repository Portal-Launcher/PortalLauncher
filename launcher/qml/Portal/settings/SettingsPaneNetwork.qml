import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Network")
    intro: qsTr("How Portal reaches the internet: through a proxy or not, how many files at once, and the services it talks to.")

    readonly property var more: SettingsUi.more
    readonly property bool proxyByHand: more !== null && (more.proxyType === "socks5" || more.proxyType === "http")

    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Internet")
            display: false
            value: Connection.offline ? qsTr("Offline") : Connection.troubled ? qsTr("Not getting through") : qsTr("Connected")
            valueColor: Connection.offline || Connection.troubled ? Theme.warning : Theme.text
        }
        SettingsFact {
            label: qsTr("Proxy")
            display: false
            value: pane.more === null ? "" : pane.more.proxyType === "system" ? (Qt.platform.os === "windows" ? qsTr("The one Windows uses") : qsTr("The one your system uses"))
                 : pane.more.proxyType === "none" ? qsTr("None")
                 : (pane.more.proxyType === "socks5" ? "SOCKS5" : "HTTP")
            detail: pane.proxyByHand ? (pane.more.proxyAddress.length > 0 ? pane.more.proxyAddress + ":" + pane.more.proxyPort : qsTr("No address yet")) : ""
            valueColor: pane.proxyByHand && pane.more.proxyAddress.length === 0 ? Theme.danger : Theme.text
        }
        SettingsFact {
            label: qsTr("At once")
            value: pane.more === null ? "" : String(pane.more.concurrentDownloads)
            detail: Connection.limit.length > 0 ? qsTr("files, held to %1").arg(Connection.limit) : qsTr("files downloading side by side")
        }
    }

    SettingsGroup {
        title: qsTr("Connection")

        SettingRow {
            id: checkRow
            objectName: "connectionCheckRow"

            readonly property bool running: Connection.state === "running"

            label: qsTr("Check the connection")
            description: qsTr("Asks each service Portal needs, and says what is wrong when one cannot be reached. Takes a few seconds.")
            keywords: "test diagnose network internet offline dns firewall captive portal slow"
            answers: qsTr("why do downloads fail; no internet; portal cannot connect; test my connection; why is it offline")

            Button {
                objectName: "connectionCheck"
                text: checkRow.running ? qsTr("Stop") : Connection.state === "done" ? qsTr("Check again") : qsTr("Check")
                onClicked: checkRow.running ? Connection.stop() : Connection.check()
            }

            below: Column {
                visible: Connection.state !== "idle"
                width: parent.width
                spacing: 10

                SettingsNote {
                    objectName: "connectionVerdict"
                    busy: checkRow.running
                    tone: checkRow.running ? "plain" : Connection.tone
                    text: checkRow.running ? qsTr("Asking the services") : Connection.verdict + ". " + Connection.advice
                    actionText: checkRow.running ? "" : qsTr("Copy")
                    actionIcon: "copy"
                    actionName: "connectionCopy"
                    onTriggered: Connection.copy()
                }
                Column {
                    width: parent.width

                    Repeater {
                        model: Connection.answers

                        Item {
                            id: service

                            required property var modelData

                            width: parent.width
                            height: 26

                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("%1: %2").arg(modelData.name).arg(modelData.detail)

                            Rectangle {
                                x: 4
                                anchors.verticalCenter: parent.verticalCenter
                                width: 6
                                height: 6
                                radius: 3
                                color: service.modelData.how === "works" ? Theme.positive : service.modelData.how === "slow" ? Theme.warning
                                     : service.modelData.how === "failed" ? Theme.danger : Theme.textDim
                            }
                            Label {
                                x: 22
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - x - how.width - 12
                                text: service.modelData.name
                                role: "small"
                                elide: Text.ElideRight
                            }
                            Label {
                                id: how
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                text: service.modelData.detail
                                role: "small"
                                color: Theme.textMuted
                            }
                        }
                    }
                }
            }
        }
        Connections {
            target: Connection
            function onCopied() {
                App.toast("success", qsTr("Result copied"), qsTr("Paste it where you are asking for help."))
            }
        }
    }

    SettingsGroup {
        title: qsTr("Proxy")

        SettingsSelectRow {
            label: qsTr("Proxy")
            description: pane.more === null ? "" : pane.more.proxyType === "system" ? (Qt.platform.os === "windows" ? qsTr("Portal uses the proxy Windows is set up with, if there is one.") : qsTr("Portal uses the proxy your system is set up with, if there is one."))
                       : pane.more.proxyType === "none" ? (Qt.platform.os === "windows" ? qsTr("Portal talks to the internet directly, whatever Windows says.") : qsTr("Portal talks to the internet directly, whatever your system says."))
                       : qsTr("Everything Portal downloads goes through the server below. The game makes its own connections.")
            keywords: "proxy socks5 http network vpn connection firewall"
            store: pane.more
            settingKey: "proxyType"
            selectName: "proxyType"
            selectWidth: 190
            options: [
                { value: "system", label: (Qt.platform.os === "windows" ? qsTr("The one Windows uses") : qsTr("The one your system uses")) },
                { value: "none", label: qsTr("None") },
                { value: "socks5", label: "SOCKS5" },
                { value: "http", label: "HTTP" }
            ]
        }

        SettingRow {
            id: proxyServerRow
            label: qsTr("Proxy server")
            description: pane.proxyByHand ? qsTr("Its address and port.") : qsTr("Only used with a SOCKS5 or HTTP proxy.")
            keywords: "proxy address host port server"
            store: pane.more
            settingKeys: ["proxyAddress", "proxyPort"]
            problemKey: "proxyAddress"
            // Needed as soon as the proxy is one you set up yourself, so it is on the page then.
            advanced: !pane.proxyByHand
            defaultText: "127.0.0.1 : 8080"
            dim: !pane.proxyByHand

            TextField {
                objectName: "proxyAddress"
                width: 170
                font.family: Theme.fontMono
                font.pixelSize: 12
                text: pane.more ? pane.more.proxyAddress : ""
                placeholderText: "127.0.0.1"
                invalid: proxyServerRow.problemText.length > 0
                Accessible.name: qsTr("Proxy address")
                onEditingFinished: {
                    pane.more.proxyAddress = text
                    text = Qt.binding(() => pane.more ? pane.more.proxyAddress : "")
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: ":"
                color: Theme.textDim
            }
            TextField {
                objectName: "proxyPort"
                width: 72
                horizontalAlignment: TextInput.AlignHCenter
                text: pane.more ? pane.more.proxyPort : ""
                validator: IntValidator { bottom: 1; top: 65535 }
                invalid: !acceptableInput
                Accessible.name: qsTr("Proxy port")
                Accessible.description: qsTr("1 to 65535")
                onTextChanged: {
                    if (activeFocus)
                        proxyServerRow.refusedText = acceptableInput ? "" : qsTr("A port is a whole number from 1 to 65535.")
                }
                onActiveFocusChanged: {
                    if (activeFocus || acceptableInput)
                        return
                    proxyServerRow.refusedText = qsTr("A port is a whole number from 1 to 65535. It stays at %1.").arg(pane.more.proxyPort)
                    text = Qt.binding(() => pane.more ? pane.more.proxyPort : "")
                }
                onEditingFinished: {
                    if (acceptableInput) {
                        pane.more.proxyPort = Number.fromLocaleString(Qt.locale(validator.locale), text)
                        proxyServerRow.refusedText = ""
                    }
                    text = Qt.binding(() => pane.more ? pane.more.proxyPort : "")
                }
            }
        }

        SettingRow {
            label: qsTr("Proxy sign-in")
            description: qsTr("Leave both empty when the proxy asks for none. The password is kept in Portal's settings file, and only ever shown as dots.")
            keywords: "proxy user username password login authentication"
            store: pane.more
            settingKeys: ["proxyUser", "proxyPassword"]
            // Needed as soon as the proxy is one you set up yourself, so it is on the page then.
            advanced: !pane.proxyByHand
            defaultText: qsTr("empty")
            describe: values => (String(values[0]).length > 0 ? values[0] : qsTr("no user")) + ", " + (String(values[1]).length > 0 ? qsTr("a password") : qsTr("no password"))
            dim: !pane.proxyByHand

            TextField {
                width: 130
                text: pane.more ? pane.more.proxyUser : ""
                placeholderText: qsTr("User name")
                Accessible.name: qsTr("Proxy user name")
                onEditingFinished: {
                    pane.more.proxyUser = text
                    text = Qt.binding(() => pane.more ? pane.more.proxyUser : "")
                }
            }
            TextField {
                objectName: "proxyPassword"
                width: 130
                text: pane.more ? pane.more.proxyPassword : ""
                placeholderText: qsTr("Password")
                echoMode: TextInput.Password
                Accessible.name: qsTr("Proxy password")
                onEditingFinished: {
                    pane.more.proxyPassword = text
                    text = Qt.binding(() => pane.more ? pane.more.proxyPassword : "")
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Downloads")

        SettingsNumberRow {
            label: qsTr("Downloads at once")
            description: qsTr("How many files are fetched side by side. Lower it when downloads fail or the connection is shaky.")
            keywords: "concurrent downloads parallel limit connection speed slow"
            store: pane.more
            settingKey: "concurrentDownloads"
            from: 1
            to: 32
            unit: qsTr("files")
        }

        SettingsSelectRow {
            label: qsTr("Download speed")
            description: qsTr("Leaves the rest of your connection to others. Covers the game, Java, mods and packs; Portal's own updates are not slowed. A change counts from the next file.")
            keywords: "limit bandwidth throttle speed cap slow megabytes"
            answers: qsTr("limit downloads; use less internet; lag while downloading; slow down downloads")
            store: pane.more
            settingKey: "downloadLimit"
            selectName: "downloadLimit"
            selectWidth: 190
            options: Connection.speeds
        }

        SettingsChoiceRow {
            label: qsTr("Hold downloads to that speed")
            keywords: "limit bandwidth throttle speed while playing game lag ping"
            store: pane.more
            settingKey: "downloadLimitWhen"
            choiceName: "downloadLimitWhen"
            present: pane.more !== null && pane.more.downloadLimit > 0
            options: [
                { value: "always", label: qsTr("Always") },
                { value: "playing", label: qsTr("While a game runs") }
            ]
        }

        SettingsNumberRow {
            label: qsTr("Jobs at once")
            description: qsTr("How many other jobs, such as checking and unpacking files, run side by side.")
            keywords: "concurrent tasks parallel limit threads"
            store: pane.more
            settingKey: "concurrentTasks"
            from: 1
            to: 32
            unit: qsTr("jobs")
        }

        SettingsNumberRow {
            label: qsTr("Retries for a failed download")
            description: qsTr("How often Portal asks again before it gives up on a file and says so.")
            keywords: "retry retries failed download attempts"
            store: pane.more
            settingKey: "downloadRetries"
            from: 0
            to: 10
            unit: qsTr("times")
        }

        SettingsNumberRow {
            label: qsTr("Wait for a server")
            description: qsTr("How long a site may stay silent before Portal stops waiting for it.")
            keywords: "timeout http request seconds slow connection"
            store: pane.more
            settingKey: "requestTimeout"
            fieldName: "requestTimeoutField"
            from: 5
            to: 600
            unit: qsTr("seconds")
        }
    }

    SettingsGroup {
        title: qsTr("Services and keys")
        caption: qsTr("Portal ships with an address or a key for each of these. A field left empty uses the one it ships with. Keys are only ever shown as dots.")

        SettingsSelectRow {
            label: qsTr("Where logs are uploaded")
            description: qsTr("The site a log goes to when you share it. Anyone with the link can read it there.")
            keywords: "pastebin paste log upload mclo.gs 0x0 hastebin paste.gg share"
            store: pane.more
            settingKey: "logUploadService"
            selectWidth: 190
            options: [
                { value: "mclogs", label: "mclo.gs" },
                { value: "nullpointer", label: "0x0.st" },
                { value: "hastebin", label: "Hastebin" },
                { value: "pastegg", label: "paste.gg" }
            ]
        }

        SettingsTextRow {
            label: qsTr("Log upload address")
            description: qsTr("For a copy of that service you host yourself.")
            keywords: "pastebin custom api base url self hosted log upload"
            store: pane.more
            settingKey: "logUploadUrl"
            mono: true
            fieldWidth: 290
            placeholder: qsTr("The service's own")
            refusal: qsTr("That is not a web address. It starts with http:// or https://.")
        }

        SettingsTextRow {
            label: qsTr("Version metadata server")
            description: qsTr("Where Portal learns which Minecraft, loader and Java versions exist.")
            keywords: "meta metadata url server override mirror"
            store: pane.more
            settingKey: "metaUrl"
            mono: true
            fieldWidth: 290
            placeholder: qsTr("Portal's own")
            refusal: qsTr("That is not a web address. It starts with https:// and names a server.")
        }

        SettingsToggleRow {
            label: qsTr("Refresh version lists before each launch")
            description: qsTr("Off, a launch uses the lists Portal already has, which is quicker and works without a connection.")
            keywords: "meta metadata refresh launch offline update index"
            store: pane.more
            settingKey: "metaRefresh"
        }

        SettingsTextRow {
            label: qsTr("Game assets server")
            description: qsTr("Where Minecraft's sounds, languages and other assets are downloaded from.")
            keywords: "resource assets url server override mirror mojang"
            store: pane.more
            settingKey: "resourceUrl"
            mono: true
            fieldWidth: 290
            placeholder: qsTr("Mojang's own")
            refusal: qsTr("That is not a web address. It starts with https:// and names a server.")
        }

        SettingsTextRow {
            label: qsTr("Old Forge libraries server")
            description: qsTr("Forge for Minecraft 1.5 and older needs a few libraries its own site no longer hands out.")
            keywords: "fml libs legacy forge url server override mirror"
            store: pane.more
            settingKey: "fmlLibsUrl"
            mono: true
            fieldWidth: 290
            placeholder: qsTr("Portal's own")
            refusal: qsTr("That is not a web address. It starts with https:// and names a server.")
        }

        SettingsTextRow {
            label: qsTr("User agent")
            description: qsTr("How Portal names itself to the sites it downloads from. $LAUNCHER_VER stands for the version.")
            keywords: "user agent header http identify"
            store: pane.more
            settingKey: "userAgent"
            mono: true
            fieldWidth: 290
            placeholder: qsTr("Portal's own")
        }

        SettingsTextRow {
            label: qsTr("Microsoft application ID")
            description: qsTr("The application Microsoft sees when you sign in. Changing it signs nobody out, but new sign-ins go through the new one.")
            keywords: "msa microsoft azure client id application sign in"
            store: pane.more
            settingKey: "msaClientId"
            fieldName: "msaClientIdField"
            mono: true
            fieldWidth: 290
            placeholder: qsTr("Portal's own")
            refusal: qsTr("That is not an application ID. It looks like 1a2b3c4d-1a2b-4c3d-8e9f-0a1b2c3d4e5f.")
        }

        SettingsTextRow {
            label: qsTr("CurseForge API key")
            description: qsTr("The key Portal searches and downloads from CurseForge with.")
            keywords: "curseforge flame api key"
            store: pane.more
            settingKey: "curseforgeKey"
            fieldName: "curseforgeKeyField"
            secret: true
            mono: true
            fieldWidth: 290
            placeholder: qsTr("Portal's own")
        }

        SettingsTextRow {
            label: qsTr("Technic client ID")
            description: qsTr("Sent along when Portal asks the Technic platform for a modpack.")
            keywords: "technic solder client id api"
            store: pane.more
            settingKey: "technicClientId"
            mono: true
            fieldWidth: 290
            placeholder: qsTr("Portal's own")
        }
    }
}
