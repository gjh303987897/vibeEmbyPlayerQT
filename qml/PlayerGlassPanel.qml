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
        radius: glass.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.11 * glass.specularStrength) }
            GradientStop { position: 0.28; color: Qt.rgba(1, 1, 1, 0.025 * glass.specularStrength) }
            GradientStop { position: 0.78; color: Qt.rgba(0, 0, 0, 0.0) }
            GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.12 * glass.specularStrength) }
        }
    }

    Rectangle {
        z: -1
        anchors.top: parent.top
        anchors.topMargin: 1
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Math.min(width * 0.35, Math.max(10, glass.radius * 0.65))
        anchors.rightMargin: Math.min(width * 0.35, Math.max(10, glass.radius * 0.65))
        height: 1
        visible: glass.specularStrength > 0 && glass.width > 36
        color: Qt.rgba(1, 1, 1, 0.22 * glass.specularStrength)
    }
}
