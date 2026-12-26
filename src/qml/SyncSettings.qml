// SPDX-License-Identifier: GPL-3.0-or-later
// Settings ▸ Sync: built-in sync with Google Drive (M10). The controller is `app.cloudSync` (Main.qml).
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import Dormer

ColumnLayout {
    id: box

    required property var app
    readonly property SyncController sync: app.cloudSync
    readonly property bool signedIn: sync.account !== ""
    // how often: presets + custom (minutes)
    readonly property var intervals: [
        { key: 1, label: i18nc("@item:inlistbox sync interval", "Every minute") },
        { key: 5, label: i18nc("@item:inlistbox sync interval", "Every 5 minutes") },
        { key: 15, label: i18nc("@item:inlistbox sync interval", "Every 15 minutes") },
        { key: 60, label: i18nc("@item:inlistbox sync interval", "Every hour") }
    ]
    property var notebookRows: []
    property var remoteOnly: []

    Layout.fillWidth: true
    spacing: 0

    function refreshNotebooks() { notebookRows = sync.localNotebooks() }
    Component.onCompleted: refreshNotebooks()
    Connections {
        target: box.sync
        function onSettingsChanged() { box.refreshNotebooks() }
        function onSynced() { box.refreshNotebooks() }
        function onRemoteNotebooksListed(folders, error) {
            if (error) {
                box.app.showPassiveNotification(error)
                return
            }
            const local = box.notebookRows.map(r => r.folder)
            box.remoteOnly = folders.filter(f => local.indexOf(f) < 0)
            remotePicker.open()
        }
        function onSignInFailed(error) { box.app.showPassiveNotification(i18n("Google sign-in failed: %1", error)) }
    }

    function statusText() {
        switch (sync.state) {
        case SyncController.Syncing: return i18n("Syncing…")
        case SyncController.Off: return i18n("Sync is off on this device.")
        case SyncController.Offline:
        case SyncController.Error:
        case SyncController.SignedOut: return sync.message
        }
        if (sync.message)
            return sync.message
        return sync.lastSync.getTime ? i18n("Last synced %1", Qt.formatDateTime(sync.lastSync, Locale.ShortFormat))
                                     : i18n("Not synced yet")
    }

    FormCard.FormHeader { title: i18nc("@title:group", "Sync") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            visible: !box.sync.available
            text: i18n("Google Drive sync isn't available")
            description: box.sync.unavailableReason
        }
        // ---- signed out ----
        FormCard.FormButtonDelegate {
            visible: box.sync.available && !box.signedIn
            enabled: !box.sync.signingIn
            text: box.sync.signingIn ? i18n("Waiting for Google in your browser…") : i18n("Sign In with Google…")
            description: i18n("Dormer keeps your notebooks in a “Dormer” folder in your Google Drive and keeps them in step with your other devices. It can only see the files it put there itself.")
            icon.source: Icons.get("folder-sync"); icon.color: "transparent"
            onClicked: box.sync.signIn()
        }
        FormCard.FormButtonDelegate {
            visible: box.sync.signingIn
            text: i18n("Cancel Sign-In")
            icon.source: Icons.get("edit-reset"); icon.color: "transparent"
            onClicked: box.sync.cancelSignIn()
        }
        // ---- signed in ----
        FormCard.FormSwitchDelegate {
            visible: box.signedIn
            text: i18n("Sync with Google Drive")
            description: box.sync.account
            checked: box.sync.enabled
            onToggled: box.sync.enabled = checked
        }
        FormCard.FormDelegateSeparator { visible: box.signedIn }
        FormCard.FormButtonDelegate {
            visible: box.signedIn
            enabled: box.sync.enabled && box.sync.state !== SyncController.Syncing
            text: i18n("Sync Now")
            description: box.statusText()
            icon.source: Icons.get("document-sync"); icon.color: "transparent"
            onClicked: box.sync.syncNow()
        }
        FormCard.FormComboBoxDelegate {
            visible: box.signedIn
            text: i18n("What to sync")
            model: [i18nc("@item:inlistbox", "The whole library"), i18nc("@item:inlistbox", "Chosen notebooks")]
            currentIndex: box.sync.wholeLibrary ? 0 : 1
            onActivated: (i) => box.sync.wholeLibrary = (i === 0)
        }
        Repeater {
            model: box.signedIn && !box.sync.wholeLibrary ? box.notebookRows : []
            delegate: FormCard.FormCheckDelegate {
                required property var modelData
                text: modelData.folder
                checked: modelData.synced
                onToggled: box.sync.setNotebookSynced(modelData.folder, checked)
            }
        }
        FormCard.FormButtonDelegate {
            visible: box.signedIn && !box.sync.wholeLibrary
            text: i18n("Get Notebooks from Google Drive…")
            description: i18n("Notebooks another device syncs that aren't on this one yet")
            icon.source: Icons.get("folder-open"); icon.color: "transparent"
            onClicked: box.sync.listRemoteNotebooks()
        }
        FormCard.FormDelegateSeparator { visible: box.signedIn }
        FormCard.FormSwitchDelegate {
            visible: box.signedIn
            text: i18n("Hide the files in Google Drive")
            description: checked
                ? i18n("Kept in Dormer's hidden app folder in your Drive, which you can't browse. Switching starts a new copy there; the old one stays until you delete it.")
                : i18n("In the “Dormer” folder of your Drive, where you can browse them and back them up.")
            checked: box.sync.hideFiles
            onToggled: box.sync.hideFiles = checked
        }
        FormCard.FormComboBoxDelegate {
            id: intervalCombo
            visible: box.signedIn
            text: i18n("Check for changes")
            model: box.intervals.concat([{ key: -1, label: i18nc("@item:inlistbox", "Custom…") }])
            textRole: "label"
            currentIndex: {
                for (let i = 0; i < box.intervals.length; ++i)
                    if (box.intervals[i].key === box.sync.intervalMinutes)
                        return i
                return box.intervals.length
            }
            onActivated: (i) => {
                if (i < box.intervals.length)
                    box.sync.intervalMinutes = box.intervals[i].key
                else
                    customInterval.forceActiveFocus()
            }
        }
        FormCard.FormSpinBoxDelegate {
            id: customInterval
            visible: box.signedIn && intervalCombo.currentIndex === box.intervals.length
            label: i18n("Minutes between checks")
            from: 1
            to: 24 * 60
            value: box.sync.intervalMinutes
            onValueChanged: if (visible) box.sync.intervalMinutes = value
        }
        FormCard.FormTextDelegate {
            visible: box.signedIn
            description: i18n("Changes you make are also sent a few seconds after you stop typing and when you switch away from Dormer. When two devices change the same page, both versions are kept and the page offers to merge them.")
        }
        FormCard.FormDelegateSeparator { visible: box.signedIn }
        FormCard.FormButtonDelegate {
            visible: box.signedIn
            text: i18n("Sign Out")
            description: i18n("Stops syncing on this device. Your notebooks stay here and in Google Drive.")
            icon.source: Icons.get("edit-reset"); icon.color: "transparent"
            onClicked: box.sync.signOut()
        }
    }

    Kirigami.PromptDialog {
        id: remotePicker
        parent: QQC2.Overlay.overlay
        title: i18nc("@title:window", "Notebooks in Google Drive")
        subtitle: box.remoteOnly.length ? i18n("Pick a notebook to bring to this device:")
                                        : i18n("Every notebook in Google Drive is already on this device.")
        standardButtons: Kirigami.Dialog.Close
        ColumnLayout {
            Repeater {
                model: box.remoteOnly
                delegate: QQC2.Button {
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    icon.source: Icons.get("folder-notes"); icon.color: "transparent"
                    onClicked: {
                        box.sync.downloadNotebook(modelData)
                        remotePicker.close()
                    }
                }
            }
        }
    }
}
