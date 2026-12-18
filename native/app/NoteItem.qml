import QtQuick

// A note pinned on the rack canvas: drag the top strip to move it, click the text to edit, x deletes. Changes are sent when you let go.
Rectangle {
    id: root
    property var engine
    property var note
    property bool dragging: false
    x: note.x; y: note.y
    width: 190; height: Math.max(70, edit.contentHeight + 38)
    radius: 6
    color: "#f5d442"
    border.width: 1; border.color: "#c9a91c"

    Rectangle { // drag strip
        width: parent.width; height: 20; radius: 6; color: "#e6c22e"
        Rectangle { y: 10; width: parent.width; height: 10; color: parent.color }
        RackText { anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter; text: "×"; color: "#5a4b00"; font.pixelSize: 15
            MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: root.engine.act("notes.remove", [root.note.id]) } }
        MouseArea {
            anchors.fill: parent; anchors.rightMargin: 24
            cursorShape: Qt.SizeAllCursor
            property point start
            onPressed: (m) => { start = Qt.point(m.x, m.y); root.dragging = true; root.parent.forceActiveFocus() }
            onPositionChanged: (m) => { if (pressed) { root.x += m.x - start.x; root.y += m.y - start.y } }
            onReleased: { root.dragging = false; root.engine.act("notes.move", [root.note.id, root.x, root.y]) }
        }
    }
    TextEdit {
        id: edit
        x: 8; y: 26; width: parent.width - 16
        text: root.note.text
        color: "#3a3000"; font.pixelSize: 12; wrapMode: TextEdit.Wrap
        selectByMouse: true
        onActiveFocusChanged: if (!activeFocus && text !== root.note.text) root.engine.act("notes.setText", [root.note.id, text])
        Keys.onEscapePressed: focus = false
    }
}
