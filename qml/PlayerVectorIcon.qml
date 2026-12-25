import QtQuick

Canvas {
    id: icon
    property string kind: "play"
    property color iconColor: "#f5f5f7"
    property bool filled: false
    property real strokeScale: 1.0
    antialiasing: true

    onKindChanged: requestPaint()
    onIconColorChanged: requestPaint()
    onFilledChanged: requestPaint()
    onStrokeScaleChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        var ctx = getContext("2d")
        var w = width
        var h = height
        if (w <= 0 || h <= 0) {
            return
        }
        ctx.clearRect(0, 0, w, h)
        ctx.save()
        ctx.fillStyle = iconColor
        ctx.strokeStyle = iconColor
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        var lw = Math.max(1.5, Math.min(w, h) * 0.082) * strokeScale
        ctx.lineWidth = lw

        if (kind === "play") {
            ctx.beginPath()
            ctx.moveTo(w * 0.36, h * 0.24)
            ctx.lineTo(w * 0.74, h * 0.50)
            ctx.lineTo(w * 0.36, h * 0.76)
            ctx.closePath()
            ctx.lineWidth = Math.max(1.4, Math.min(w, h) * 0.065)
            ctx.fill()
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "pause") {
            var barW = w * 0.145
            var barH = h * 0.50
            var r = barW * 0.38
            ctx.beginPath()
            ctx.roundedRect(w * 0.30, h * 0.25, barW, barH, r, r)
            ctx.roundedRect(w * 0.555, h * 0.25, barW, barH, r, r)
            ctx.fill()
            ctx.restore()
            return
        }

        if (kind === "back") {
            ctx.beginPath()
            ctx.moveTo(w * 0.62, h * 0.20)
            ctx.lineTo(w * 0.32, h * 0.50)
            ctx.lineTo(w * 0.62, h * 0.80)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "chevronRight") {
            ctx.beginPath()
            ctx.moveTo(w * 0.38, h * 0.22)
            ctx.lineTo(w * 0.66, h * 0.50)
            ctx.lineTo(w * 0.38, h * 0.78)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "close") {
            ctx.beginPath()
            ctx.moveTo(w * 0.26, h * 0.26)
            ctx.lineTo(w * 0.74, h * 0.74)
            ctx.moveTo(w * 0.74, h * 0.26)
            ctx.lineTo(w * 0.26, h * 0.74)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "check") {
            ctx.lineWidth = Math.max(1.7, Math.min(w, h) * 0.10) * strokeScale
            ctx.beginPath()
            ctx.moveTo(w * 0.20, h * 0.53)
            ctx.lineTo(w * 0.41, h * 0.74)
            ctx.lineTo(w * 0.80, h * 0.28)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "plus") {
            ctx.beginPath()
            ctx.moveTo(w * 0.50, h * 0.22)
            ctx.lineTo(w * 0.50, h * 0.78)
            ctx.moveTo(w * 0.22, h * 0.50)
            ctx.lineTo(w * 0.78, h * 0.50)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "previous" || kind === "next") {
            var isPrev = kind === "previous"
            var capW = w * 0.09
            ctx.beginPath()
            ctx.roundedRect(isPrev ? w * 0.24 : w * 0.67, h * 0.28, capW, h * 0.44, capW * 0.4, capW * 0.4)
            ctx.fill()
            ctx.beginPath()
            if (isPrev) {
                ctx.moveTo(w * 0.68, h * 0.27)
                ctx.lineTo(w * 0.36, h * 0.50)
                ctx.lineTo(w * 0.68, h * 0.73)
            } else {
                ctx.moveTo(w * 0.32, h * 0.27)
                ctx.lineTo(w * 0.64, h * 0.50)
                ctx.lineTo(w * 0.32, h * 0.73)
            }
            ctx.closePath()
            ctx.fill()
            ctx.restore()
            return
        }

        if (kind === "rewind15" || kind === "forward15") {
            ctx.lineWidth = Math.max(1.5, Math.min(w, h) * 0.068) * strokeScale
            ctx.save()
            ctx.translate(w / 2, h / 2)
            if (kind === "forward15") {
                ctx.scale(-1, 1)
            }
            var rad = w * 0.36
            ctx.beginPath()
            ctx.arc(0, h * 0.03, rad, -Math.PI * 0.5, -Math.PI * 2.26, true)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(w * 0.11, -h * 0.43)
            ctx.lineTo(-w * 0.02, -h * 0.33)
            ctx.lineTo(w * 0.11, -h * 0.23)
            ctx.stroke()
            ctx.restore()
            ctx.font = "600 " + Math.round(h * 0.33) + "px sans-serif"
            ctx.textAlign = "center"
            ctx.textBaseline = "middle"
            ctx.fillText("15", w / 2, h * 0.55)
            ctx.restore()
            return
        }

        if (kind === "volumeHigh" || kind === "volumeLow" || kind === "volumeMute") {
            ctx.beginPath()
            ctx.moveTo(w * 0.12, h * 0.38)
            ctx.lineTo(w * 0.28, h * 0.38)
            ctx.lineTo(w * 0.48, h * 0.21)
            ctx.lineTo(w * 0.48, h * 0.79)
            ctx.lineTo(w * 0.28, h * 0.62)
            ctx.lineTo(w * 0.12, h * 0.62)
            ctx.closePath()
            ctx.fill()
            if (kind === "volumeLow") {
                ctx.beginPath()
                ctx.arc(w * 0.49, h * 0.50, w * 0.21, -0.72, 0.72)
                ctx.stroke()
            } else if (kind === "volumeHigh") {
                ctx.beginPath()
                ctx.arc(w * 0.49, h * 0.50, w * 0.20, -0.72, 0.72)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(w * 0.49, h * 0.50, w * 0.35, -0.80, 0.80)
                ctx.stroke()
            } else {
                ctx.beginPath()
                ctx.moveTo(w * 0.62, h * 0.36)
                ctx.lineTo(w * 0.86, h * 0.64)
                ctx.moveTo(w * 0.86, h * 0.36)
                ctx.lineTo(w * 0.62, h * 0.64)
                ctx.stroke()
            }
            ctx.restore()
            return
        }

        if (kind === "subtitles") {
            var bubbleR = Math.max(2.5, w * 0.14)
            ctx.beginPath()
            ctx.roundedRect(w * 0.11, h * 0.18, w * 0.78, h * 0.56, bubbleR, bubbleR)
            if (filled) {
                ctx.fill()
            } else {
                ctx.stroke()
            }
            ctx.beginPath()
            ctx.moveTo(w * 0.26, h * 0.74)
            ctx.lineTo(w * 0.21, h * 0.86)
            ctx.lineTo(w * 0.39, h * 0.74)
            if (filled) {
                ctx.closePath()
                ctx.fill()
            } else {
                ctx.stroke()
            }
            if (filled) {
                ctx.strokeStyle = "#141418"
            }
            ctx.beginPath()
            ctx.moveTo(w * 0.26, h * 0.40)
            ctx.lineTo(w * 0.74, h * 0.40)
            ctx.moveTo(w * 0.26, h * 0.54)
            ctx.lineTo(w * 0.58, h * 0.54)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "audioTrack") {
            ctx.lineWidth = Math.max(1.7, Math.min(w, h) * 0.095) * strokeScale
            var bars = [
                { x: 0.18, half: 0.12 },
                { x: 0.34, half: 0.24 },
                { x: 0.50, half: 0.34 },
                { x: 0.66, half: 0.21 },
                { x: 0.82, half: 0.13 }
            ]
            for (var i = 0; i < bars.length; ++i) {
                ctx.beginPath()
                ctx.moveTo(w * bars[i].x, h * (0.50 - bars[i].half))
                ctx.lineTo(w * bars[i].x, h * (0.50 + bars[i].half))
                ctx.stroke()
            }
            ctx.restore()
            return
        }

        if (kind === "speed") {
            ctx.beginPath()
            ctx.arc(w * 0.50, h * 0.56, w * 0.36, Math.PI * 0.85, Math.PI * 2.15, false)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(w * 0.50, h * 0.56)
            ctx.lineTo(w * 0.69, h * 0.37)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(w * 0.50, h * 0.56, Math.max(1.6, w * 0.07), 0, Math.PI * 2)
            ctx.fill()
            ctx.restore()
            return
        }

        if (kind === "info") {
            ctx.beginPath()
            ctx.arc(w * 0.50, h * 0.50, w * 0.38, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(w * 0.50, h * 0.33, Math.max(1.1, w * 0.055), 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.moveTo(w * 0.50, h * 0.46)
            ctx.lineTo(w * 0.50, h * 0.69)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "pip" || kind === "restore") {
            var frameR = Math.max(2.0, w * 0.11)
            ctx.beginPath()
            ctx.roundedRect(w * 0.10, h * 0.18, w * 0.80, h * 0.64, frameR, frameR)
            ctx.stroke()
            if (kind === "pip") {
                var insetR = Math.max(1.4, w * 0.06)
                ctx.beginPath()
                ctx.roundedRect(w * 0.48, h * 0.46, w * 0.32, h * 0.26, insetR, insetR)
                ctx.fill()
            } else {
                ctx.beginPath()
                ctx.moveTo(w * 0.66, h * 0.64)
                ctx.lineTo(w * 0.34, h * 0.36)
                ctx.lineTo(w * 0.56, h * 0.36)
                ctx.moveTo(w * 0.34, h * 0.36)
                ctx.lineTo(w * 0.34, h * 0.56)
                ctx.stroke()
            }
            ctx.restore()
            return
        }

        if (kind === "fullscreen") {
            ctx.beginPath()
            ctx.moveTo(w * 0.56, h * 0.20)
            ctx.lineTo(w * 0.80, h * 0.20)
            ctx.lineTo(w * 0.80, h * 0.44)
            ctx.moveTo(w * 0.80, h * 0.20)
            ctx.lineTo(w * 0.54, h * 0.46)
            ctx.moveTo(w * 0.44, h * 0.80)
            ctx.lineTo(w * 0.20, h * 0.80)
            ctx.lineTo(w * 0.20, h * 0.56)
            ctx.moveTo(w * 0.20, h * 0.80)
            ctx.lineTo(w * 0.46, h * 0.54)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "exitFullscreen") {
            ctx.beginPath()
            ctx.moveTo(w * 0.54, h * 0.24)
            ctx.lineTo(w * 0.54, h * 0.46)
            ctx.lineTo(w * 0.76, h * 0.46)
            ctx.moveTo(w * 0.80, h * 0.20)
            ctx.lineTo(w * 0.55, h * 0.45)
            ctx.moveTo(w * 0.46, h * 0.76)
            ctx.lineTo(w * 0.46, h * 0.54)
            ctx.lineTo(w * 0.24, h * 0.54)
            ctx.moveTo(w * 0.20, h * 0.80)
            ctx.lineTo(w * 0.45, h * 0.55)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "channels") {
            var tvR = Math.max(2.0, w * 0.11)
            ctx.beginPath()
            ctx.roundedRect(w * 0.12, h * 0.18, w * 0.76, h * 0.54, tvR, tvR)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(w * 0.34, h * 0.84)
            ctx.lineTo(w * 0.66, h * 0.84)
            ctx.moveTo(w * 0.28, h * 0.37)
            ctx.lineTo(w * 0.72, h * 0.37)
            ctx.moveTo(w * 0.28, h * 0.53)
            ctx.lineTo(w * 0.58, h * 0.53)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "streamQuality") {
            ctx.beginPath()
            ctx.arc(w * 0.50, h * 0.44, Math.max(1.5, w * 0.065), 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.moveTo(w * 0.50, h * 0.50)
            ctx.lineTo(w * 0.50, h * 0.82)
            ctx.stroke()
            for (var arcIdx = 0; arcIdx < 2; ++arcIdx) {
                var radius = w * (arcIdx === 0 ? 0.21 : 0.36)
                ctx.beginPath()
                ctx.arc(w * 0.50, h * 0.44, radius, -0.78, 0.78)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(w * 0.50, h * 0.44, radius, Math.PI - 0.78, Math.PI + 0.78)
                ctx.stroke()
            }
            ctx.restore()
            return
        }

        if (kind === "settings") {
            var cx = w * 0.50
            var cy = h * 0.50
            var rOuter = w * 0.42
            var rBody = w * 0.30
            var rInner = w * 0.14
            var teeth = 8
            ctx.beginPath()
            for (var ti = 0; ti < teeth; ++ti) {
                var a0 = (ti / teeth) * Math.PI * 2 - Math.PI / 2
                var step = (Math.PI * 2) / teeth
                var a1 = a0 + step * 0.16
                var a2 = a0 + step * 0.34
                var a3 = a0 + step * 0.66
                var a4 = a0 + step * 0.84
                if (ti === 0) {
                    ctx.moveTo(cx + Math.cos(a0) * rBody, cy + Math.sin(a0) * rBody)
                } else {
                    ctx.lineTo(cx + Math.cos(a0) * rBody, cy + Math.sin(a0) * rBody)
                }
                ctx.lineTo(cx + Math.cos(a1) * rOuter, cy + Math.sin(a1) * rOuter)
                ctx.lineTo(cx + Math.cos(a2) * rOuter, cy + Math.sin(a2) * rOuter)
                ctx.lineTo(cx + Math.cos(a3) * rBody, cy + Math.sin(a3) * rBody)
                ctx.lineTo(cx + Math.cos(a4) * rBody, cy + Math.sin(a4) * rBody)
            }
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(cx, cy, rInner, 0, Math.PI * 2)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "lock" || kind === "unlock") {
            var bodyR = Math.max(2.2, w * 0.11)
            ctx.beginPath()
            ctx.roundedRect(w * 0.21, h * 0.46, w * 0.58, h * 0.38, bodyR, bodyR)
            ctx.stroke()

            ctx.beginPath()
            if (kind === "lock") {
                ctx.moveTo(w * 0.32, h * 0.46)
                ctx.lineTo(w * 0.32, h * 0.34)
                ctx.arc(w * 0.50, h * 0.34, w * 0.18, Math.PI, 0, false)
                ctx.lineTo(w * 0.68, h * 0.46)
            } else {
                ctx.moveTo(w * 0.32, h * 0.46)
                ctx.lineTo(w * 0.32, h * 0.30)
                ctx.arc(w * 0.50, h * 0.30, w * 0.18, Math.PI, -0.22, false)
            }
            ctx.stroke()

            ctx.beginPath()
            ctx.arc(w * 0.50, h * 0.62, Math.max(1.2, w * 0.055), 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.moveTo(w * 0.50, h * 0.64)
            ctx.lineTo(w * 0.50, h * 0.72)
            ctx.stroke()
            ctx.restore()
            return
        }

        if (kind === "pin" || kind === "pinned") {
            ctx.beginPath()
            ctx.moveTo(w * 0.28, h * 0.16)
            ctx.lineTo(w * 0.72, h * 0.16)
            ctx.lineTo(w * 0.68, h * 0.45)
            ctx.lineTo(w * 0.82, h * 0.62)
            ctx.lineTo(w * 0.18, h * 0.62)
            ctx.lineTo(w * 0.32, h * 0.45)
            ctx.closePath()
            if (kind === "pinned") {
                ctx.fill()
            }
            ctx.moveTo(w * 0.50, h * 0.62)
            ctx.lineTo(w * 0.50, h * 0.89)
            ctx.stroke()
            ctx.restore()
            return
        }

        ctx.restore()
    }
}
