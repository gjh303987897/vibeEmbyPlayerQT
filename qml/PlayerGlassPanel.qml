import QtQuick

Rectangle {
    id: glass
    property real surfaceOpacity: 0.78
    property real cornerRadius: 20
    property real specularStrength: 1.0
    property color tintColor: Qt.rgba(0.08, 0.085, 0.105, surfaceOpacity)
    property color rimColor: Qt.rgba(1, 1, 1, 0.16)

    radius: cornerRadius
    color: tintColor
    border.width: 1
    border.color: rimColor
    clip: true

    Rectangle {
        z: -2
        anchors.fill: parent
        anchors.margins: 1
        radius: Math.max(0, glass.radius - 1)
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.11 * glass.specularStrength) }
            GradientStop { position: 0.28; color: Qt.rgba(1, 1, 1, 0.025 * glass.specularStrength) }
            GradientStop { position: 0.78; color: Qt.rgba(0, 0, 0, 0.0) }
            GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.12 * glass.specularStrength) }
        }
    }

    Rectangle {
        z: -1
        readonly property real topEdgeInset: Math.max(glass.radius, 12)
        x: topEdgeInset
        y: 1
        width: Math.max(0, glass.width - topEdgeInset * 2)
        height: 1
        visible: glass.specularStrength > 0 && glass.width > topEdgeInset * 2 + 8
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.0) }
            GradientStop { position: 0.12; color: Qt.rgba(1, 1, 1, 0.20 * glass.specularStrength) }
            GradientStop { position: 0.88; color: Qt.rgba(1, 1, 1, 0.20 * glass.specularStrength) }
            GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.0) }
        }
    }
}
