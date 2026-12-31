import QtQuick
import Portal
import Portal.Backend

// What a press in the bell, on Home or on a message does when it opens something in this window.
// The rest is answered by the backends that told of it (see NoticesBackend.h).
Item {
    id: actions

    Connections {
        target: Notices
        function onActed(action, key) {
            switch (action) {
            case "account.signIn": {
                // Straight into the sign-in the Accounts section already has. Signing in again is for the account that
                // ran out; somebody without the game picks another one.
                const block = Library.playBlock || {}
                App.navigateRequested("settings", { section: "accounts" })
                Accounts.beginSignIn(block.fix === "signInAgain" ? block.accountId || "" : "")
                break
            }
            case "portal.report": {
                const crash = Diagnostics.lastCrash
                if (!crash || !crash.id)
                    break
                report.active = true
                report.item.openFor(crash.id, crash)
                break
            }
            case "invite.look":
                invite.active = true
                invite.item.show(key)
                break
            }
        }
    }

    // Portal's own crash. Once it has been looked at the notice goes; the report stays in Settings, About.
    Loader {
        id: report
        active: false
        sourceComponent: PortalReportDialog {
            onClosed: {
                if (isCrash)
                    Diagnostics.dismissCrash()
            }
        }
    }
    Loader {
        id: invite
        active: false
        source: active ? "../friends/PackInviteSheet.qml" : ""
    }
}
