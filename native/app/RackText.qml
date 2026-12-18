import QtQuick

// Text for things drawn on the rack canvas. Rack draws its modules inside a `world` item scaled by the zoom, and text
// drawn through a scale is soft at every zoom but 100%: curve glyphs are unhinted and native glyphs become stretched
// bitmaps. RackText lays its text out at the size it has on screen (font size x zoom) with hinted native glyphs and
// undoes the world's scale for that text alone, so the glyphs land 1:1 on screen pixels (the native text shader snaps
// them to whole pixels, so fractional pan and module positions do not blur them either).
// Use it like Text: sizes, letter spacing and the width/height it reports are in rack units. Outside a rack (no
// ancestor with a `textZoom` property) it is plain native text.
Item {
    id: root
    property alias text: label.text
    property alias color: label.color
    property alias horizontalAlignment: label.horizontalAlignment
    property alias verticalAlignment: label.verticalAlignment
    property alias elide: label.elide
    property font font: Qt.application.font

    property Item zoomSource: null              // the nearest ancestor carrying `textZoom` (Rack's world)
    readonly property real k: zoomSource && zoomSource.textZoom > 0 ? zoomSource.textZoom : 1

    implicitWidth: label.implicitWidth / k
    implicitHeight: label.implicitHeight / k

    Text {
        id: label
        transformOrigin: Item.TopLeft
        scale: 1 / root.k
        width: root.width * root.k
        height: root.height * root.k
        renderType: Text.NativeRendering
        font.family: root.font.family
        font.weight: root.font.weight
        font.italic: root.font.italic
        font.capitalization: root.font.capitalization
        font.letterSpacing: root.font.letterSpacing * root.k
        // whole pixel sizes: hinting works on the pixel grid, and it bounds the number of glyph caches while zooming
        font.pixelSize: Math.max(1, Math.round((root.font.pixelSize > 0 ? root.font.pixelSize : root.font.pointSize * 4 / 3) * root.k))
    }

    function findZoomSource() {
        for (let p = parent; p; p = p.parent)
            if (p.textZoom !== undefined) return p
        return null
    }
    onParentChanged: zoomSource = findZoomSource()
    // delegates can be put into the tree above us after we are created: look again once everything is in place
    Component.onCompleted: { zoomSource = findZoomSource(); if (!zoomSource) Qt.callLater(() => { zoomSource = findZoomSource() }) }
}
