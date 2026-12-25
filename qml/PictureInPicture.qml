import QtQuick
import QtQuick.Window

Window {
    id: pip
    required property Window playerWindow
    required property var video
    required property Component controls
    required property bool animationsEnabled
    property bool pinned: true
    onPinnedChanged: if (presented) Qt.callLater(keepControlsAbove)
    property bool presented: false
    property bool controlsShown: true
    readonly property bool controlsVisible: transport.visible
    property int previousVisibility: Window.Windowed
    property real aspectRatio: 16 / 9
    signal stopRequested()
    signal restored()
    signal transferFailed()

    // An owned Tool window would disappear with the minimized main window.
    transientParent: null
    flags: Qt.Window | Qt.FramelessWindowHint | (pinned ? Qt.WindowStaysOnTopHint : 0)
    color: "black"
    minimumWidth: Math.max(256, Math.ceil(148 * aspectRatio))
    minimumHeight: Math.round(minimumWidth / aspectRatio)

    function open() {
        if (presented) return
        previousVisibility = playerWindow.visibility
        screen = playerWindow.screen
        const dimensions = video.videoResolution.split(" x ")
        aspectRatio = dimensions.length === 2
            ? Math.max(0.5, Math.min(3, Number(dimensions[0]) / Number(dimensions[1]))) : 16 / 9
        const area = windowAppearanceController.availableGeometry(playerWindow)
        width = Math.max(minimumWidth, Math.min(420, area.width - 48,
            Math.floor(Math.min(460, area.height - 48) * aspectRatio)))
        height = Math.round(width / aspectRatio)
        x = area.x + Math.max(0, area.width - width - 24)
        y = area.y + Math.max(0, area.height - height - 24)
        if (Qt.platform.os === "windows") {
            // Expose the target HWND before Win32 SetParent moves the live mpv
            // child window into it, avoiding reparenting into a hidden surface.
            showNormal()
            if (!video.setPictureInPictureWindow(pip)) {
                hide()
                transferFailed()
                return
            }
            presented = true
        } else {
            if (!video.setPictureInPictureWindow(pip)) {
                transferFailed()
                return
            }
            presented = true
            showNormal()
        }
        playerWindow.showMinimized()
        raise()
        keepControlsAbove()
        overlay.requestActivate()
        reveal()
    }

    // macOS does not stack a transient Tool window above its parent, so the
    // controls overlay could end up behind the video window after raise().
    function keepControlsAbove() {
        if (!overlay.visible) return
        if (Qt.platform.os === "osx") windowAppearanceController.attachChildWindow(pip, overlay)
        else overlay.raise()
    }

    function restore() {
        if (!presented) return
        if (Qt.platform.os === "windows") {
            presented = false
            fadeDelay.stop()
            // Restore the main HWND before Win32 SetParent moves the mpv child
            // back so libmpv never attaches to an iconic (0x0) parent window.
            playerWindow.showNormal()
            if (previousVisibility === Window.FullScreen) playerWindow.showFullScreen()
            else if (previousVisibility === Window.Maximized) playerWindow.showMaximized()
            if (!video.setPictureInPictureWindow(null)) {
                hide()
                transferFailed()
                return
            }
        } else {
            if (!video.setPictureInPictureWindow(null)) {
                transferFailed()
                return
            }
            presented = false
            fadeDelay.stop()
            if (Qt.platform.os !== "osx") playerWindow.showNormal()
            if (previousVisibility === Window.FullScreen) playerWindow.showFullScreen()
            else if (previousVisibility === Window.Maximized) playerWindow.showMaximized()
            else if (Qt.platform.os === "osx") playerWindow.showNormal()
        }
        hide()
        playerWindow.raise()
        playerWindow.requestActivate()
        restored()
    }

    function reveal() {
        controlsShown = true
        fadeDelay.restart()
    }

    function handleKey(event) {
        if (event.key === Qt.Key_Escape) restore()
        else if (event.key === Qt.Key_Space) video.togglePause()
        else if (event.key === Qt.Key_Left && video.duration > 0) video.seekRelative(-15)
        else if (event.key === Qt.Key_Right && video.duration > 0) video.seekRelative(15)
        else return
        event.accepted = true
        reveal()
    }

    onClosing: function(event) {
        event.accepted = false
        stopRequested()
    }
    Connections {
        target: pip.playerWindow
        enabled: Qt.platform.os !== "osx"
        function onVisibilityChanged() {
            // Fullscreen can briefly become Windowed on its way to Minimized.
            // Read the settled state before treating this as a taskbar restore.
            if (pip.presented) Qt.callLater(pip.checkPlayerVisibility)
        }
    }
    Connections {
        target: windowAppearanceController
        enabled: Qt.platform.os === "osx"
        function onMacWindowTransitionFinished(visibility) {
            if (!pip.presented) return
            if (visibility === Window.Windowed) pip.restore()
            else if (visibility === Window.FullScreen) pip.playerWindow.showMinimized()
            else if (visibility === Window.Minimized) {
                const area = windowAppearanceController.availableGeometry(pip)
                pip.x = Math.max(area.x, Math.min(pip.x, area.x + area.width - pip.width - 24))
                pip.y = Math.max(area.y, Math.min(pip.y, area.y + area.height - pip.height - 24))
                pip.raise()
                pip.keepControlsAbove()
                overlay.requestActivate()
                pip.reveal()
            }
        }
    }
    function checkPlayerVisibility() {
        if (presented && playerWindow.visible && playerWindow.visibility !== Window.Minimized)
            restore()
    }
    Item {
        focus: true
        Keys.onPressed: event => pip.handleKey(event)
    }
    Timer {
        id: fadeDelay
        interval: 2000
        onTriggered: {
            if (pointer.pressed || pip.video.seeking || transport.item?.seeking) restart()
            else pip.controlsShown = false
        }
    }

    // Native video sits above the scene graph. Keep a single input surface
    // over it even after the transport controls have faded away.
    Window {
        id: overlay
        objectName: "pictureInPictureOverlay"
        transientParent: pip
        flags: Qt.Tool | Qt.FramelessWindowHint | (pip.pinned ? Qt.WindowStaysOnTopHint : 0)
        color: "#01000000"
        visible: pip.presented && pip.visible && pip.visibility !== Window.Minimized
        onVisibleChanged: if (visible) Qt.callLater(pip.keepControlsAbove)
        x: pip.x
        y: pip.y
        width: pip.width
        height: pip.height
        onClosing: function(event) {
            event.accepted = false
            pip.stopRequested()
        }

        Item {
            anchors.fill: parent
            focus: true
            Keys.onPressed: event => pip.handleKey(event)
            HoverHandler {
                onPointChanged: pip.reveal()
            }
            MouseArea {
                id: pointer
                anchors.fill: parent
                property point origin
                property point windowOrigin
                onPressed: function(mouse) {
                    pip.reveal()
                    origin = mapToGlobal(mouse.x, mouse.y)
                    windowOrigin = Qt.point(pip.x, pip.y)
                }
                onPositionChanged: function(mouse) {
                    if (!pressed) return
                    const position = mapToGlobal(mouse.x, mouse.y)
                    pip.x = windowOrigin.x + position.x - origin.x
                    pip.y = windowOrigin.y + position.y - origin.y
                }
                onDoubleClicked: pip.restore()
                onWheel: function(wheel) {
                    pip.video.setVolume(pip.video.volume + Math.sign(wheel.angleDelta.y) * 5)
                    pip.reveal()
                }
            }
            Loader {
                id: transport
                anchors.fill: parent
                active: pip.presented
                sourceComponent: pip.controls
                visible: opacity > 0
                enabled: pip.controlsShown
                opacity: pip.controlsShown ? 1 : 0
                Behavior on opacity {
                    NumberAnimation { duration: pip.animationsEnabled ? 160 : 0; easing.type: Easing.OutCubic }
                }
            }
            function applyResize(initial, widthLimit, deltaWidth, anchorRight, anchorBottom) {
                pip.width = Math.max(pip.minimumWidth, Math.min(widthLimit, Math.round(initial.width + deltaWidth)))
                pip.height = Math.round(pip.width / pip.aspectRatio)
                if (anchorRight) pip.x = initial.x + initial.width - pip.width
                if (anchorBottom) pip.y = initial.y + initial.height - pip.height
            }
            Repeater {
                model: 4
                MouseArea {
                    required property int index
                    readonly property bool horizontal: index < 2
                    readonly property bool leading: index % 2 === 0
                    property point start
                    property rect initial
                    property real widthLimit
                    x: horizontal ? (leading ? 0 : parent.width - width) : 14
                    y: horizontal ? 14 : (leading ? 0 : parent.height - height)
                    width: horizontal ? 6 : Math.max(0, parent.width - 28)
                    height: horizontal ? Math.max(0, parent.height - 28) : 6
                    cursorShape: horizontal ? Qt.SizeHorCursor : Qt.SizeVerCursor
                    onPressed: function(mouse) {
                        start = mapToGlobal(mouse.x, mouse.y)
                        initial = Qt.rect(pip.x, pip.y, pip.width, pip.height)
                        const area = windowAppearanceController.availableGeometry(pip)
                        widthLimit = Math.floor(Math.min(area.width, area.height * pip.aspectRatio))
                    }
                    onPositionChanged: function(mouse) {
                        if (!pressed) return
                        const position = mapToGlobal(mouse.x, mouse.y)
                        const delta = horizontal
                            ? (position.x - start.x) * (leading ? -1 : 1)
                            : (position.y - start.y) * (leading ? -1 : 1) * pip.aspectRatio
                        parent.applyResize(initial, widthLimit, delta, horizontal && leading, !horizontal && leading)
                    }
                }
            }
            Repeater {
                model: 4
                MouseArea {
                    required property int index
                    readonly property bool leftCorner: index % 2 === 0
                    readonly property bool topCorner: index < 2
                    property point start
                    property rect initial
                    property real widthLimit
                    width: 14
                    height: 14
                    x: leftCorner ? 0 : parent.width - width
                    y: topCorner ? 0 : parent.height - height
                    cursorShape: leftCorner === topCorner ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                    onPressed: function(mouse) {
                        start = mapToGlobal(mouse.x, mouse.y)
                        initial = Qt.rect(pip.x, pip.y, pip.width, pip.height)
                        const area = windowAppearanceController.availableGeometry(pip)
                        widthLimit = Math.floor(Math.min(area.width, area.height * pip.aspectRatio))
                    }
                    onPositionChanged: function(mouse) {
                        if (!pressed) return
                        const position = mapToGlobal(mouse.x, mouse.y)
                        const dx = (position.x - start.x) * (leftCorner ? -1 : 1)
                        const dy = (position.y - start.y) * (topCorner ? -1 : 1)
                        // Project the drag onto the video's diagonal to avoid jumps
                        // when the pointer changes its dominant direction.
                        const slope = 1 / pip.aspectRatio
                        const delta = (dx + dy * slope) / (1 + slope * slope)
                        parent.applyResize(initial, widthLimit, delta, leftCorner, topCorner)
                    }
                }
            }
        }
    }
}
