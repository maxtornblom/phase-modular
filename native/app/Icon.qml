import QtQuick
import QtQuick.Shapes

// PHASE's own icons: solid, straight edged shapes in one colour, details cut out of them. A 24x24 drawing scaled to `size`.
// s: solid (a shape inside a shape is a hole), l: line
Item {
    id: root
    property string name: "play"
    property real size: 14
    property color color: Theme.text
    readonly property var icons: ({
        "play": { s: "M6.5 4L20 12 6.5 20z" },
        "stop": { s: "M5.5 5.5h13v13h-13z" },
        "record": { s: "M7 12a5 5 0 1 0 10 0a5 5 0 1 0 -10 0z", l: "M3.3 12a8.7 8.7 0 1 0 17.4 0a8.7 8.7 0 1 0 -17.4 0z" },
        "dice": { s: "M7.5 3.5h13v13l-4 4h-13v-13z M6.8 8.5a1.7 1.7 0 1 0 3.4 0a1.7 1.7 0 1 0 -3.4 0z M13.8 15.5a1.7 1.7 0 1 0 3.4 0a1.7 1.7 0 1 0 -3.4 0z M10.3 12a1.7 1.7 0 1 0 3.4 0a1.7 1.7 0 1 0 -3.4 0z" },
        "lock": { s: "M4.5 10.5h15v10.5h-15z M11 13.5h2v4.5h-2z", l: "M8 10.5V8a4 4 0 0 1 8 0v2.5" },
        "unlock": { s: "M4.5 10.5h15v10.5h-15z M11 13.5h2v4.5h-2z", l: "M8 10.5V7a4 4 0 0 1 7.8 -1.2" },
        "copy": { s: "M9 9h11.5v11.5h-11.5z", l: "M6.5 14.5h-2v-10h10v2" },
        "save": { s: "M3.5 3.5h13l4 4v13h-17z M8 5.5h6.5v4h-6.5z M7 13h10v7.5h-10z M9 15h6v1.3h-6z M9 17.6h6v1.3h-6z" },
        "open": { l: "M3.5 17V5h6l2.3 2.7h6.7v2.3", s: "M6.8 11.3H22.5l-3.3 8.7H3.5z" },
        "file": { s: "M5 3h9.5L19 7.5V21H5z M8 10.5h8v1.6h-8z M8 13.7h8v1.6h-8z M8 16.9h5v1.6h-5z" },
        "plus": { l: "M12 5v14 M5 12h14" },
        "minus": { l: "M5 12h14" },
        "x": { l: "M6 6l12 12 M18 6L6 18" },
        "chevron": { l: "M5.5 9l6.5 6.5L18.5 9" },
        "lanes": { l: "M5.5 16V8h13v8", s: "M3 15h5v5h-5z M16 15h5v5h-5z" },
        "hang": { l: "M5.5 8c.5 14 12.5 14 13 0", s: "M3 4h5v5h-5z M16 4h5v5h-5z" },
        "pencil": { s: "M3.5 20.5l1.2-5.7L14 5.5l4.5 4.5-9.3 9.3z M15.5 4l2-2L22 6.5l-2 2z" },
        "scissors": { l: "M3.2 6.5a2.8 2.8 0 1 0 5.6 0a2.8 2.8 0 1 0 -5.6 0z M3.2 17.5a2.8 2.8 0 1 0 5.6 0a2.8 2.8 0 1 0 -5.6 0z M8.3 8.3L21 18.5 M8.3 15.7L21 5.5" },
        "metronome": { s: "M8.5 2.5h7L20 21.5H4z M10.3 5h3.4l2.3 10.5H8z", l: "M11.8 16L18.6 5" },
        "power": { l: "M12 3v9 M7 6.5a7.5 7.5 0 1 0 10 0" },
        "patch": { s: "M2.4 5.8a3.6 3.6 0 1 0 7.2 0a3.6 3.6 0 1 0 -7.2 0z M4.7 5.8a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0 -2.6 0z M14.4 18.2a3.6 3.6 0 1 0 7.2 0a3.6 3.6 0 1 0 -7.2 0z M16.7 18.2a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0 -2.6 0z", l: "M6 9.4c0 7 12-2 12 5.2" },
        "star": { s: "M12 2.8l2.8 6 6.5.8-4.8 4.5 1.2 6.5L12 17.4l-5.7 3.2 1.2-6.5L2.7 9.6l6.5-.8z" },
        "notes2": { l: "M9.5 6h11.5 M9.5 12h11.5 M9.5 18h11.5", s: "M3 4.5h3v3h-3z M3 10.5h3v3h-3z M3 16.5h3v3h-3z" },
        "notes": { s: "M3 14.5h5v5h-5z M9.5 9.5h5v5h-5z M16 4.5h5v5h-5z" },
        "wave": { l: "M2 12c3.3-9.5 6.7-9.5 10 0s6.7 9.5 10 0 M2 12c3.3 9.5 6.7 9.5 10 0s6.7-9.5 10 0" },
        "drum": { s: "M3.5 11c1.2 2 4.5 3.2 8.5 3.2s7.3-1.2 8.5-3.2v5.5c0 2.2-3.8 4-8.5 4s-8.5-1.8-8.5-4z", l: "M4.5 8c0 1.9 3.4 3.3 7.5 3.3s7.5-1.4 7.5-3.3S16.1 4.7 12 4.7 4.5 6.1 4.5 8z" },
        "filter": { l: "M2.5 6.5H10c5.5 0 5 11 11.5 11", s: "M2.5 10.5H9c4 0 4 9.5 9 9.5H2.5z" },
        "envelope": { l: "M3 19.5L8 5l4.5 7.5H17l4 7z" },
        "sparkle": { s: "M3.5 9.5h5v5h-5z", l: "M12 7a7 7 0 0 1 0 10 M16 3.8a11.5 11.5 0 0 1 0 16.4" },
        "tidy": { s: "M3.5 3.5h7.5v10h-7.5z M3.5 15.5h7.5v5h-7.5z M13 3.5h7.5v5h-7.5z M13 10.5h7.5v10h-7.5z" },
        "fit": { s: "M8.5 8.5h7v7h-7z", l: "M4 9V4h5 M15 4h5v5 M20 15v5h-5 M9 20H4v-5" },
        "settings": { s: "M7 4.5h4.5v7h-4.5z M12.5 12.5h4.5v7h-4.5z", l: "M3 8h4 M11.5 8H21 M3 16h9.5 M17 16h4" },
        "racks": { s: "M3.5 3.5h7.5v7.5h-7.5z M13 13h7.5v7.5h-7.5z", l: "M14 4.5h5.5v5.5h-5.5z M4.5 14h5.5v5.5h-5.5z" },
        "mixer": { s: "M3 13h5v4h-5z M9.5 6h5v4h-5z M16 11h5v4h-5z", l: "M5.5 3v10 M5.5 17v4 M12 3v3 M12 10v11 M18.5 3v8 M18.5 15v6" },
        "arrange": { s: "M3 4.5h10v4h-10z M8 10h13v4h-13z M3 15.5h7v4h-7z M12.5 15.5h6v4h-6z" },
        "sidebar": { l: "M3.5 5h17v14h-17z", s: "M6 7.5h4.5v9h-4.5z" },
        "download": { l: "M12 3v12 M7 10.5l5 5 5-5 M4 16v4.5h16V16" },
        "sun": { s: "M7.5 12a4.5 4.5 0 1 0 9 0a4.5 4.5 0 1 0 -9 0z", l: "M12 2v3 M12 19v3 M2 12h3 M19 12h3 M4.9 4.9L7 7 M17 17l2.1 2.1 M4.9 19.1L7 17 M17 7l2.1-2.1" },
        "moon": { s: "M20.8 14.5A9 9 0 1 1 9.5 3.2a7.3 7.3 0 0 0 11.3 11.3z" },
        "shuffle": { l: "M2.5 7H6c6 0 5 10 11 10h3 M2.5 17H6c1.7 0 2.9-.8 3.8-1.9 M13.2 8.9C14.1 7.8 15.3 7 17 7h3 M17.5 3.5L21 7l-3.5 3.5 M17.5 13.5L21 17l-3.5 3.5" },
        "trash": { s: "M5.5 9h13l-1 12h-11z M9.3 12h1.6v6h-1.6z M13.1 12h1.6v6h-1.6z", l: "M3.5 6.5h17 M9 3.5h6" },
        "search": { l: "M4 10.5a6.5 6.5 0 1 0 13 0a6.5 6.5 0 1 0 -13 0z M15.3 15.3L21 21" },
        "hand": { s: "M12 1.8l4 4.7H8z M12 22.2l-4-4.7h8z M1.8 12l4.7-4v8z M22.2 12l-4.7 4V8z", l: "M12 6v12 M6 12h12" },
        "cursor": { s: "M4.5 3l16 8.2-7 2.3-2.8 7z" },
        "gauge": { l: "M5.5 18.5a9 9 0 1 1 13 0 M12 12.5L16.5 7", s: "M9.4 12.5a2.6 2.6 0 1 0 5.2 0a2.6 2.6 0 1 0 -5.2 0z" },
        "undo": { l: "M4.5 8.5H14a5.5 5.5 0 0 1 0 11H8 M9 4L4.5 8.5 9 13" },
        "redo": { l: "M19.5 8.5H10a5.5 5.5 0 0 0 0 11h6 M15 4l4.5 4.5L15 13" },
        "meter": { s: "M3.5 16.5h4.5v4h-4.5z M3.5 11h4.5v4h-4.5z M9.75 16.5h4.5v4h-4.5z M9.75 11h4.5v4h-4.5z M9.75 5.5h4.5v4h-4.5z M16 16.5h4.5v4h-4.5z" },
        "sine": { l: "M2 12c2.5-8 7.5-8 10 0s7.5 8 10 0" },
        "tri": { l: "M2 16L7 6l10 12 5-10" },
        "saw": { l: "M3 18V6l9 12V6l9 12" },
        "square": { l: "M2 17h5V7h6v10h6V7h3" },
        "loop": { l: "M4 12h12 M12 8l4 4-4 4 M20 6v12" }
    })
    readonly property var icon: icons[name] || ({})
    width: size; height: size

    Shape {
        x: -root.size * 0.04; y: x; scale: root.size / 24 * 1.08
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        ShapePath { strokeColor: "transparent"; strokeWidth: 0; fillColor: root.icon.s ? root.color : "transparent"; fillRule: ShapePath.OddEvenFill; PathSvg { path: root.icon.s || "" } }
        ShapePath { strokeColor: root.icon.l ? root.color : "transparent"; strokeWidth: 2.1; fillColor: "transparent"; capStyle: ShapePath.FlatCap; joinStyle: ShapePath.MiterJoin; PathSvg { path: root.icon.l || "" } }
    }
}
