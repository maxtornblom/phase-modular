import QtQuick

// The frame of every popup window: a grey page with a white bar on top (title, hint, close) and, with `actions`, one at the bottom.
// The dialog's content goes on the page. A click beside it, Escape or the x closes it, unless it is `busy`.
Item {
    id: root
    property string title: ""
    property string hint: ""
    property real sheetWidth: 560
    property real pageHeight: 480                 // wanted height of the page; it shrinks to fit the window
    property bool busy: false
    property alias actions: right.data            // buttons at the bottom right
    property alias extras: left.data              // and at the bottom left
    property alias head: headSlot.data            // instead of the title
    default property alias content: page.data
    readonly property bool hasFoot: right.children.length + left.children.length > 0
    signal closed
    visible: false
    anchors.fill: parent

    function close() { if (!busy) { visible = false; closed() } }
    Shortcut { sequence: "Escape"; enabled: root.visible && !Prefs.menuOpen; onActivated: root.close() }

    Rectangle { anchors.fill: parent; color: Theme.scrim; MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: root.close(); onWheel: (w) => { w.accepted = true } } }   // scrolling in a dialog must not reach the rack behind it

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, root.sheetWidth)
        height: Math.min(parent.height - 40, root.pageHeight + bar.height + (root.hasFoot ? foot.height : 0))
        radius: 14; color: Theme.bg; border.width: 1; border.color: Theme.border
        MouseArea { anchors.fill: parent; onWheel: (w) => { w.accepted = true } }   // clicks inside do not close

        Rectangle {
            id: bar
            x: 1; y: 1; width: parent.width - 2; height: 44; topLeftRadius: 8; topRightRadius: 8; color: Theme.topbar
            Text { id: name; visible: root.title !== ""; x: 16; anchors.verticalCenter: parent.verticalCenter; text: root.title; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold }
            Text { anchors.left: name.right; anchors.leftMargin: 12; anchors.right: shut.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: root.hint; color: Theme.dim; font.pixelSize: 12; elide: Text.ElideRight }
            Item { id: headSlot; x: 16; height: parent.height; width: parent.width - 70 }
            Rectangle {
                id: shut
                anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                width: 28; height: 28; radius: 8; opacity: root.busy ? 0.4 : 1; color: xm.containsMouse ? Theme.hover : Theme.surface
                Icon { anchors.centerIn: parent; name: "x"; size: 13; color: Theme.text }
                MouseArea { id: xm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.close() }
            }
            Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: Theme.line }
        }
        Item { id: page; x: 1; anchors.top: bar.bottom; anchors.bottom: root.hasFoot ? foot.top : parent.bottom; width: parent.width - 2; clip: true }
        Rectangle {
            id: foot
            visible: root.hasFoot
            x: 1; anchors.bottom: parent.bottom; anchors.bottomMargin: 1; width: parent.width - 2; height: 48; bottomLeftRadius: 8; bottomRightRadius: 8; color: Theme.topbar
            Rectangle { width: parent.width; height: 1; color: Theme.line }
            Row { id: left; x: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 6 }
            Row { id: right; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 6 }
        }
    }
}
