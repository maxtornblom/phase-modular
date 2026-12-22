import QtQuick
import QtQuick.Shapes

// A stroke icon from the web app's icon set (src/ui/Icon.tsx): a 24x24 drawing scaled to `size`.
Item {
    id: root
    property string name: "play"
    property real size: 14
    property color color: Theme.text
    readonly property bool filled: name === "play" || name === "stop" || name === "record" || name === "cursor"
    readonly property var paths: ({
        "play": "M7 5l12 7-12 7z",
        "stop": "M6 6h12v12H6z",
        "dice": "M5 5h14v14H5z M9 9h.01 M15 15h.01 M15 9h.01 M9 15h.01",
        "lock": "M7 11V8a5 5 0 0110 0v3 M5 11h14v9H5z",
        "copy": "M9 9h10v10H9z M5 15V5h10",
        "unlock": "M7 11V8a5 5 0 019.6-1.9 M5 11h14v9H5z",
        "save": "M5 4h11l3 3v13H5z M8 4v5h7V4 M8 20v-6h8v6",
        "open": "M3 7h6l2 2h10v10H3z",
        "file": "M6 3h8l4 4v14H6z M14 3v4h4",
        "plus": "M12 5v14 M5 12h14",
        "lanes": "M4 4v6a3 3 0 003 3h10a3 3 0 013 3v4 M9 4v3a2 2 0 002 2h9 M4 15v5",
        "hang": "M4 5c0 16 16 16 16 0 M8 5c0 6 8 6 8 0",
        "pencil": "M5 19l1-4L16 5l3 3L9 18z M14 7l3 3",
        "scissors": "M8 8l12 9 M8 16L20 7 M8.5 6.5a2.5 2.5 0 10-5 0 2.5 2.5 0 005 0z M8.5 17.5a2.5 2.5 0 10-5 0 2.5 2.5 0 005 0z",
        "minus": "M5 12h14",
        "metronome": "M8 4h8l3 16H5z M12 16l5-10 M6 15h12",
        "chevron": "M6 9l6 6 6-6",
        "power": "M12 4v8 M7.5 6.8a7 7 0 109 0",
        "patch": "M7 3v5 M4 3v5 M3 8h5v3a2.5 2.5 0 01-5 0z M5.5 14v3a3.5 3.5 0 007 0V8a3.5 3.5 0 017 0v5 M17 13h5v3a2.5 2.5 0 01-5 0z M18 19v2 M21 19v2",
        "star": "M12 4l2.4 5 5.6.8-4 3.9 1 5.5-5-2.6-5 2.6 1-5.5-4-3.9 5.6-.8z",
        "notes": "M4 6h11 M4 12h8 M4 18h6 M19 6v10 M19 16a2 2 0 11-4 0 2 2 0 014 0z",
        "wave": "M3 10v4 M7 6v12 M11 3v18 M15 8v8 M19 5v14",
        "drum": "M4 9a8 3.5 0 1016 0 8 3.5 0 00-16 0z M4 9v7c0 2 3.6 3.5 8 3.5s8-1.5 8-3.5V9",
        "filter": "M3 8h8c4 0 4 9 10 9",
        "envelope": "M3 19L8 5l4 7h5l4 7",
        "sparkle": "M11 4l1.8 5.2L18 11l-5.2 1.8L11 18l-1.8-5.2L4 11l5.2-1.8z M19 16v4 M17 18h4",
        "tidy": "M4 4h4v7H4z M11 4h9v7h-9z M4 14h9v7H4z M16 14h4v7h-4z",
        "fit": "M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5",
        "settings": "M4 7h9 M17 7h3 M4 17h3 M11 17h9 M13 5v4h4V5z M7 15v4h4v-4z",
        "racks": "M4 5h7v6H4z M13 5h7v6h-7z M4 13h7v6H4z M13 13h7v6h-7z",
        "mixer": "M6 4v16 M12 4v16 M18 4v16 M4 9h4 M10 15h4 M16 8h4",
        "arrange": "M4 6h10 M4 12h16 M4 18h7 M16 18h4",
        "sidebar": "M4 5h16v14H4z M9 5v14",
        "record": "M12 7a5 5 0 100 10 5 5 0 000-10z",
        "download": "M12 4v11 M7 11l5 5 5-5 M5 20h14",
        "sun": "M12 8a4 4 0 100 8 4 4 0 000-8z M12 2v2 M12 20v2 M2 12h2 M20 12h2 M5 5l1.5 1.5 M17.5 17.5L19 19 M5 19l1.5-1.5 M17.5 6.5L19 5",
        "moon": "M20 14.5A8 8 0 019.5 4 8 8 0 1020 14.5z",
        "shuffle": "M4 7h3c5 0 5 10 10 10h3 M17 14l3 3-3 3 M4 17h3c1.5 0 2.5-1 3.5-2 M17 4l3 3-3 3 M13.5 9C14.5 8 15.5 7 17 7h3",
        "trash": "M5 7h14 M9 7V4h6v3 M7 7l1 13h8l1-13",
        "x": "M6 6l12 12 M18 6L6 18",
        "search": "M17 11a6 6 0 11-12 0 6 6 0 0112 0z M20 20l-4.5-4.5",
        "hand": "M8 13V6a1.5 1.5 0 013 0v5 M11 11V4.5a1.5 1.5 0 013 0V11 M14 11V6a1.5 1.5 0 013 0v8a6 6 0 01-6 6h-1a6 6 0 01-5-3l-2-4a1.5 1.5 0 012.5-1.5L8 14",
        "cursor": "M6 3l12 9-5 1 3 6-3 1.5-3-6-4 3z",
        "gauge": "M3 12a9 9 0 1018 0 9 9 0 00-18 0z M12 12l4-4",
        "undo": "M9 14L4 9l5-5 M4 9h10a6 6 0 010 12h-3",
        "redo": "M15 14l5-5-5-5 M20 9H10a6 6 0 000 12h3",
        "meter": "M5 20V11 M10 20V4 M15 20V13 M20 20V8",
        "loop": "M4 12h12 M12 8l4 4-4 4 M20 6v12",
        "sine": "M2 12c2.5-8 7.5-8 10 0s7.5 8 10 0",
        "tri": "M2 16L7 6l10 12 5-10",
        "saw": "M3 18V6l9 12V6l9 12",
        "square": "M2 17h5V7h6v10h6V7h3"
    })
    width: size; height: size

    Shape {
        scale: root.size / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: root.color
            strokeWidth: 2
            fillColor: root.filled ? root.color : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.paths[root.name] || "" }
        }
    }
}
