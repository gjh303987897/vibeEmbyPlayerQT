import QtQuick

Item {
    id: sheen
    property real cornerRadius: 1
    property real peakOpacity: 0.16
    property real sweepPosition: -1
    readonly property real slant: height * 0.35
    readonly property real halfBandWidth: Math.max(50, width * 0.24) / 2
    readonly property real bandCenter: sweepPosition * (width + slant + 4 * halfBandWidth)
        - 2 * halfBandWidth

    visible: sweepPosition > -1 && sweepPosition < 1 && width > 2 && height > 2

    Loader {
        anchors.fill: parent
        sourceComponent: sheen.GraphicsInfo.api === GraphicsInfo.Software ? softwareSheen : shaderSheen
    }

    Component {
        id: shaderSheen

        ShaderEffect {
            objectName: "shaderSheen"
            property size cardSize: Qt.size(width, height)
            property real cornerRadius: sheen.cornerRadius
            property real peakOpacity: sheen.peakOpacity
            property real slant: sheen.slant
            property real halfBandWidth: sheen.halfBandWidth
            property real bandCenter: sheen.bandCenter
            fragmentShader: "qrc:/app/shaders/service-card-sheen.frag.qsb"
        }
    }

    Component {
        id: softwareSheen

        Canvas {
            objectName: "softwareSheen"
            property real cornerRadius: sheen.cornerRadius
            property real peakOpacity: sheen.peakOpacity
            property real bandCenter: sheen.bandCenter

            onWidthChanged: if (visible) requestPaint()
            onHeightChanged: if (visible) requestPaint()
            onCornerRadiusChanged: if (visible) requestPaint()
            onPeakOpacityChanged: if (visible) requestPaint()
            onBandCenterChanged: if (visible) requestPaint()
            onVisibleChanged: if (visible) requestPaint()

            onPaint: {
                var context = getContext("2d")
                context.clearRect(0, 0, width, height)
                if (!visible) {
                    return
                }
                context.save()
                var radius = Math.min(cornerRadius, width / 2 - 1, height / 2 - 1)
                context.beginPath()
                context.moveTo(1 + radius, 1)
                context.lineTo(width - 1 - radius, 1)
                context.quadraticCurveTo(width - 1, 1, width - 1, 1 + radius)
                context.lineTo(width - 1, height - 1 - radius)
                context.quadraticCurveTo(width - 1, height - 1, width - 1 - radius, height - 1)
                context.lineTo(1 + radius, height - 1)
                context.quadraticCurveTo(1, height - 1, 1, height - 1 - radius)
                context.lineTo(1, 1 + radius)
                context.quadraticCurveTo(1, 1, 1 + radius, 1)
                context.closePath()
                context.clip()

                var left = bandCenter - sheen.halfBandWidth
                var right = bandCenter + sheen.halfBandWidth
                var topOffset = sheen.slant / 2
                var gradient = context.createLinearGradient(left, 0, right, 0)
                gradient.addColorStop(0, Qt.rgba(1, 1, 1, 0))
                gradient.addColorStop(0.5, Qt.rgba(1, 1, 1, peakOpacity))
                gradient.addColorStop(1, Qt.rgba(1, 1, 1, 0))
                context.fillStyle = gradient
                context.beginPath()
                context.moveTo(left - topOffset, 0)
                context.lineTo(right + topOffset, 0)
                context.lineTo(right - topOffset, height)
                context.lineTo(left - topOffset, height)
                context.closePath()
                context.fill()
                context.restore()
            }
        }
    }
}
