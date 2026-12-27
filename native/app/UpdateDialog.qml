import QtQuick
import QtQuick.Controls

// A new version: what is new, and the button that gets it (or the download page, for a copy PHASE cannot replace itself).
Sheet {
    id: root
    property var updater
    readonly property string st: updater ? updater.state : ""
    readonly property bool offered: updater ? updater.offered : false
    objectName: "update"
    z: 60
    title: offered ? "PHASE " + updater.latest : "Update"
    hint: updater ? "You have " + updater.version : ""
    sheetWidth: 520; pageHeight: 400
    busy: updater ? updater.busy : false
    function open() { visible = true; flick.contentY = 0 }

    extras: Btn { visible: root.offered && root.updater.canInstall && !root.busy; text: "Download page"; onClicked: root.updater.openReleasePage() }
    actions: [
        Btn { visible: !root.busy; text: "Not now"; onClicked: root.close() },
        Btn { visible: root.st === "downloading"; text: "Cancel"; onClicked: root.updater.cancel() },
        Btn {
            objectName: "update-go"
            visible: !root.busy; accent: true
            text: root.offered && root.updater.canInstall ? (root.st === "failed" ? "Try again" : "Update and restart") : "Open the download page"
            onClicked: root.offered && root.updater.canInstall ? root.updater.install() : root.updater.openReleasePage()
        }
    ]

    Column {
        id: top
        x: 18; y: 16; width: parent.width - 36; spacing: 10
        Text {
            width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; font.pixelSize: 13; lineHeight: 1.25
            color: Theme.text
            text: root.st === "failed" ? root.updater.message
                : root.st === "downloading" ? "Downloading, " + Math.round(root.updater.progress * 100) + "%"
                : root.st === "testing" ? "Checking that the new version works on this computer..."
                : root.st === "installing" ? "Installing. PHASE closes and opens again with your rack as it is now."
                : root.offered && root.updater.canInstall ? "PHASE downloads it, closes, and opens again with your rack as it is now."
                : "This copy of PHASE cannot update itself. You can get the new version from the download page."
        }
        Rectangle {
            visible: root.busy; width: parent.width; height: 6; radius: 3; color: Theme.ringOff
            Rectangle { height: 6; radius: 3; color: Theme.accent; width: parent.width * (root.st === "downloading" ? root.updater.progress : 1) }
        }
        Text { visible: root.offered; text: "What is new"; color: Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
    }
    Flickable {
        id: flick
        visible: root.offered
        anchors { left: parent.left; right: parent.right; top: top.bottom; bottom: parent.bottom; leftMargin: 18; rightMargin: 8; topMargin: 8; bottomMargin: 12 }
        contentHeight: notes.implicitHeight; clip: true; boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        Text { // (plain text: whatever a release says, it cannot load or link anything)
            id: notes
            width: parent.width - 14; wrapMode: Text.WordWrap; textFormat: Text.PlainText; lineHeight: 1.3
            text: root.updater && root.updater.notes !== "" ? root.updater.notes : "See the download page."
            color: Theme.text; font.pixelSize: 13
        }
    }
}
