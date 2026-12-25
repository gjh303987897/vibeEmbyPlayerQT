import QtQuick

Row {
    id: board
    property string text: ""
    property int slotCount: 4
    property bool singleFlap: false
    property bool animationsEnabled: true
    property int cellWidth: 11
    property int cellHeight: 20
    property int fontSize: 11
    property color textColor: "#f5f5f7"
    property color tileTopColor: "#262831"
    property color tileBottomColor: "#1b1d24"
    property color tileBorderColor: "#26ffffff"
    property int flipDuration: 260

    spacing: 1.5

    function paddedSlots(sourceText, count) {
        var s = sourceText ? String(sourceText) : ""
        if (singleFlap) {
            return [s]
        }
        var trimmed = s.length > count ? s.slice(s.length - count) : s
        var out = []
        var pad = count - trimmed.length
        for (var i = 0; i < pad; ++i) {
            out.push("")
        }
        for (var j = 0; j < trimmed.length; ++j) {
            out.push(trimmed.charAt(j))
        }
        return out
    }

    readonly property var slots: paddedSlots(text, Math.max(1, slotCount))

    Repeater {
        model: board.singleFlap ? 1 : Math.max(1, board.slotCount)

        delegate: Item {
            id: cell
            required property int index
            readonly property string targetGlyph: index < board.slots.length ? board.slots[index] : ""
            readonly property bool isPunctuation: !board.singleFlap && (targetGlyph === "." || targetGlyph === ":")
            readonly property bool isBlank: targetGlyph.length === 0 && displayedGlyph.length === 0 && !flipping

            property bool initialized: false
            property string displayedGlyph: ""
            property string previousGlyph: ""
            property real flipPhase: 1.0
            readonly property bool flipping: flipPhase < 0.999
            readonly property int halfH: Math.floor(height / 2)

            visible: board.singleFlap ? targetGlyph.length > 0 || flipping : !isBlank
            width: board.singleFlap ? board.cellWidth : (isPunctuation ? 5 : board.cellWidth)
            height: board.cellHeight

            onTargetGlyphChanged: {
                if (!initialized) {
                    displayedGlyph = targetGlyph
                    previousGlyph = targetGlyph
                    flipPhase = 1.0
                    initialized = true
                    return
                }
                if (targetGlyph === displayedGlyph) {
                    return
                }
                if (!board.animationsEnabled || isPunctuation) {
                    flipAnimation.stop()
                    previousGlyph = targetGlyph
                    displayedGlyph = targetGlyph
                    flipPhase = 1.0
                    return
                }
                previousGlyph = displayedGlyph
                displayedGlyph = targetGlyph
                flipAnimation.restart()
            }

            Component.onCompleted: {
                if (!initialized) {
                    displayedGlyph = targetGlyph
                    previousGlyph = targetGlyph
                    flipPhase = 1.0
                    initialized = true
                }
            }

            SequentialAnimation {
                id: flipAnimation
                NumberAnimation {
                    target: cell
                    property: "flipPhase"
                    from: 0.0
                    to: 0.5
                    duration: Math.round(board.flipDuration * 0.48)
                    easing.type: Easing.InCubic
                }
                NumberAnimation {
                    target: cell
                    property: "flipPhase"
                    from: 0.5
                    to: 1.0
                    duration: Math.round(board.flipDuration * 0.52)
                    easing.type: Easing.OutCubic
                }
            }

            // Punctuation (decimal point / colon) stays sleek without a bulky flap tile
            Text {
                visible: cell.isPunctuation
                anchors.centerIn: parent
                text: cell.displayedGlyph
                color: board.textColor
                font.pixelSize: board.fontSize
                font.weight: Font.DemiBold
            }

            // Mechanical split-flap card
            Item {
                visible: !cell.isPunctuation
                anchors.fill: parent

                // Subtle outer frame for the split-flap slot
                Rectangle {
                    anchors.fill: parent
                    radius: 3.5
                    color: board.tileBottomColor
                    border.width: 1
                    border.color: board.tileBorderColor
                }

                // 1. Static Top Half — reveals NEW glyph as old top flap drops away
                Item {
                    x: 1
                    y: 1
                    width: Math.max(0, parent.width - 2)
                    height: Math.max(0, cell.halfH - 1)
                    clip: true

                    Rectangle {
                        width: parent.width
                        height: cell.height - 2
                        radius: 2.5
                        color: board.tileTopColor
                    }

                    Text {
                        x: 0
                        y: -1
                        width: parent.width
                        height: cell.height
                        text: cell.displayedGlyph
                        color: board.textColor
                        font.pixelSize: board.fontSize
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                // 2. Static Bottom Half — holds OLD glyph until new bottom flap snaps down
                Item {
                    x: 1
                    y: cell.halfH
                    width: Math.max(0, parent.width - 2)
                    height: Math.max(0, parent.height - cell.halfH - 1)
                    clip: true

                    Rectangle {
                        y: -(cell.halfH - 1)
                        width: parent.width
                        height: cell.height - 2
                        radius: 2.5
                        color: board.tileBottomColor
                    }

                    Text {
                        x: 0
                        y: -cell.halfH
                        width: parent.width
                        height: cell.height
                        text: cell.flipping ? cell.previousGlyph : cell.displayedGlyph
                        color: board.textColor
                        font.pixelSize: board.fontSize
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    // Cast shadow from the falling upper flap
                    Rectangle {
                        anchors.fill: parent
                        color: "#000000"
                        opacity: cell.flipping && cell.flipPhase < 0.5
                            ? (cell.flipPhase * 2.0) * 0.42 : 0.0
                    }
                }

                // 3. Falling Top Flap (Phase 1: 0° -> 90°, showing OLD glyph)
                Item {
                    id: fallingFlap
                    visible: cell.flipping && cell.flipPhase < 0.5
                    x: 1
                    y: 1
                    width: Math.max(0, parent.width - 2)
                    height: Math.max(0, cell.halfH - 1)
                    clip: true

                    transform: Scale {
                        origin.x: fallingFlap.width / 2
                        origin.y: fallingFlap.height
                        yScale: Math.max(0.01, Math.cos(Math.min(1.0, cell.flipPhase * 2.0) * Math.PI * 0.5))
                    }

                    Rectangle {
                        width: parent.width
                        height: cell.height - 2
                        radius: 2.5
                        color: board.tileTopColor
                    }

                    Text {
                        x: 0
                        y: -1
                        width: parent.width
                        height: cell.height
                        text: cell.previousGlyph
                        color: board.textColor
                        font.pixelSize: board.fontSize
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    Rectangle {
                        anchors.fill: parent
                        color: "#000000"
                        opacity: Math.min(1.0, cell.flipPhase * 2.0) * 0.55
                    }
                }

                // 4. Landing Bottom Flap (Phase 2: 90° -> 0°, showing NEW glyph)
                Item {
                    id: landingFlap
                    visible: cell.flipping && cell.flipPhase >= 0.5
                    x: 1
                    y: cell.halfH
                    width: Math.max(0, parent.width - 2)
                    height: Math.max(0, parent.height - cell.halfH - 1)
                    clip: true

                    transform: Scale {
                        origin.x: landingFlap.width / 2
                        origin.y: 0
                        yScale: Math.max(0.01, Math.sin(Math.min(1.0, (cell.flipPhase - 0.5) * 2.0) * Math.PI * 0.5))
                    }

                    Rectangle {
                        y: -(cell.halfH - 1)
                        width: parent.width
                        height: cell.height - 2
                        radius: 2.5
                        color: board.tileBottomColor
                    }

                    Text {
                        x: 0
                        y: -cell.halfH
                        width: parent.width
                        height: cell.height
                        text: cell.displayedGlyph
                        color: board.textColor
                        font.pixelSize: board.fontSize
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    Rectangle {
                        anchors.fill: parent
                        color: "#000000"
                        opacity: (1.0 - Math.min(1.0, (cell.flipPhase - 0.5) * 2.0)) * 0.48
                    }
                }

                // 5. Mechanical center split hinge seam
                Rectangle {
                    x: 1
                    y: cell.halfH - 0.5
                    width: Math.max(0, parent.width - 2)
                    height: 1
                    color: "#99000000"
                }
            }
        }
    }
}
