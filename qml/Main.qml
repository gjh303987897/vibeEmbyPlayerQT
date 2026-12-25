import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window
import VibePlayer 1.0

ApplicationWindow {
    id: root
    width: 1240
    height: 780
    minimumWidth: 980
    minimumHeight: 640
    visible: false
    title: t("app.title")
    color: theme.bg
    font: appViewModel.interfaceFont
    flags: Qt.Window | (Qt.platform.os === "windows" ? Qt.FramelessWindowHint : 0)

    property int pendingDeleteRow: -1
    property string pendingTsslDeleteDigest: ""
    property var selectedTsslRows: []
    property var selectedTsslRowSet: ({})
    property string selectedTsslBatchDate: ""
    // Batch dates are only known once the lazy batch scan finishes, so the date the
    // dialog wants to start on has to be held until those options exist.
    property string pendingTsslBatchDate: ""
    property int pendingScheduledDeleteRow: -1
    property int dragFromRow: -1
    property bool playerImmersive: false
    readonly property bool usesCustomTitleBar: Qt.platform.os === "windows"
    readonly property bool usesMacUnifiedTitleBar: Qt.platform.os === "osx"
    readonly property int macTrafficLightsInset: root.usesMacUnifiedTitleBar && root.visibility !== Window.FullScreen
        ? (windowAppearanceController.titleBarLeftInset > 0 ? windowAppearanceController.titleBarLeftInset : 80)
        : 0
    property string downloadWarningTitle: ""
    property string downloadWarningMessage: ""
    // vmDarkTheme flips the instant the user toggles; darkTheme is the *visual*
    // theme and only flips inside themeApplyPalette (under the dissolve cover).
    // All the `darkTheme ? …` color expressions in this file follow the visual
    // one, so nothing recolors before the snapshot covers the screen - the first
    // themeApplyPalette in Component.onCompleted breaks the initializer binding.
    readonly property bool vmDarkTheme: appViewModel.effectiveTheme !== "light"
    property bool darkTheme: appViewModel.effectiveTheme !== "light"
    readonly property bool traditionalHomeSelected: (appViewModel.serviceType === "Emby"
                && appViewModel.embyHomeLayout === "traditional")
            || (appViewModel.serviceType === "Jellyfin"
                && appViewModel.jellyfinHomeLayout === "traditional")
    property bool useTraditionalMediaHome: appViewModel.currentView === "home" && traditionalHomeSelected
    property bool useTraditionalPlayer: appViewModel.playerLayout === "traditional"
    property bool immersiveMediaHome: appViewModel.currentView === "home"
        && !root.useTraditionalMediaHome
    // Theme switch animation (see VIBEDOCS/ThemeTransition.md): the toggle's own
    // slide plays first; ~220ms later the page dissolves toward the new palette.
    // The dissolve is a *snapshot*: grabToImage() captures the current frame once,
    // the live palette flips to the target underneath it, and the snapshot fades out
    // to reveal the new theme. Visually every component morphs to its target color;
    // per-frame cost is one GPU texture blend. The earlier variants (per-token
    // ColorAnimation Behaviors, then timer-stepped palette blends) re-evaluated the
    // 500+ `theme.*` dependent bindings per update and saturated the UI thread.
    readonly property alias theme: themePalette
    readonly property int themeMorphDuration: 900
    readonly property int themeMorphDelayMs: 300
    
    // 性能优化组件
    ImageCacheManager {
        id: imageCacheManager
        maxCacheSizeMB: 100
    }
    
    DataProcessManager {
        id: dataProcessManager
    }
    
    BindingOptimizer {
        id: bindingOptimizer
    }
    // False until startup settles: the async restore of the saved theme must apply
    // instantly, not animate.
    property bool themeMorphArmed: false
    property bool windowControlsRevealed: false
    readonly property bool windowControlsAvailable: root.usesCustomTitleBar
        && root.visibility !== Window.FullScreen
    readonly property bool audioPlayerVisible: appViewModel.currentView === "player"
        && appViewModel.webDavAudioPlaybackActive
    readonly property bool embyWindowControlsHoverMode: root.windowControlsAvailable
        && appViewModel.serviceType === "Emby"
        && (appViewModel.currentView === "home"
            || appViewModel.currentView === "library"
            || appViewModel.currentView === "search"
            || appViewModel.currentView === "details")
    readonly property bool windowControlsShouldShow: root.windowControlsAvailable
        && (root.embyWindowControlsHoverMode
            ? root.windowControlsRevealed : (windowHeader.applicationToolbarVisible || root.audioPlayerVisible))

    onEmbyWindowControlsHoverModeChanged: {
        windowControlsRevealTimer.stop()
        windowControlsHideTimer.stop()
        root.windowControlsRevealed = false
    }
    // Infuse / Apple TV inspired palette: neutral (not blue-tinted) charcoal
    // layers, hairline separators and Apple system accent colors. White text
    // sits on `primary` in many places, so the accent keeps >= 3:1 contrast.
    property var dark: ({
        dark: true,
        bg: "#0A0A0C",           // window background
        surface: "#141417",      // panels, dialogs
        elevated: "#1C1C20",     // cards, controls
        elevatedHover: "#2A2A30",
        input: "#18181C",
        text: "#F5F5F7",
        muted: "#A1A1A8",
        subtle: "#6E6E76",
        border: "#2C2C32",       // hairline
        primary: "#0A84FF",      // Apple systemBlue (dark)
        primaryHover: "#409CFF",
        danger: "#FF453A",
        success: "#30D158",
        warning: "#FFD60A",
        errorBg: "#3A1D1F",
        errorText: "#FFD9D6",
        shadow: "#CC000000"
    })
    property var light: ({
        dark: false,
        bg: "#F2F2F7",
        surface: "#FFFFFF",
        elevated: "#FFFFFF",
        elevatedHover: "#E9E9EE",
        input: "#FFFFFF",
        text: "#1D1D1F",
        muted: "#6E6E73",
        subtle: "#8E8E93",
        border: "#DCDCE1",
        primary: "#007AFF",      // Apple systemBlue (light)
        primaryHover: "#0062CC",
        danger: "#FF3B30",
        success: "#34C759",
        warning: "#FF9500",
        errorBg: "#FFF0EF",
        errorText: "#A8071A",
        shadow: "#22000000"
    })

    // Live palette consumed by every `theme.*` binding. Plain color properties with
    // NO bindings: the only writer is themeApplyPalette(), so nothing can snap over
    // an in-flight dissolve.
    QtObject {
        id: themePalette
        readonly property int controlRadius: 10
        readonly property int panelRadius: 18
        readonly property int headingSize: 24
        readonly property color mediaAccent: "#FFAA45"
        readonly property color mediaInk: "#271707"
        readonly property color mediaFocus: darkTheme ? mediaAccent : "#AC5000"
        readonly property color mediaMuted: darkTheme ? muted : "#36363B"
        readonly property int controlHeight: 38
        readonly property color controlFill: darkTheme ? "#232328" : "#FFFFFF"
        readonly property color controlHover: darkTheme ? "#2F2F36" : "#F9F9FC"
        readonly property color controlPressed: darkTheme ? "#38383F" : "#E7E7ED"
        readonly property color controlEdge: darkTheme ? "#38383F" : "#D6D6DF"
        readonly property color hoverEdge: darkTheme ? "#5A5A63" : "#AEAEB9"
        readonly property color selectionTint: root.withAlpha(mediaAccent, darkTheme ? 0.14 : 0.19)
        readonly property color destructiveText: darkTheme ? "#FF938B" : "#AC2624"
        readonly property color actionHover: "#FFC071"
        readonly property color actionPressed: "#F39231"
        readonly property int mediaGutter: Math.round(Math.min(68, Math.max(32, root.width * 0.038)))
        property color bg: dark.bg
        property color surface: dark.surface
        property color elevated: dark.elevated
        property color elevatedHover: dark.elevatedHover
        property color input: dark.input
        property color text: dark.text
        property color muted: dark.muted
        property color subtle: dark.subtle
        property color border: dark.border
        property color primary: dark.primary
        property color primaryHover: dark.primaryHover
        property color danger: dark.danger
        property color success: dark.success
        property color warning: dark.warning
        property color errorBg: dark.errorBg
        property color errorText: dark.errorText
        property color shadow: dark.shadow
    }

    function themeApplyPalette(p) {
        // Single flip point for every color in the app: palette tokens AND the
        // bool driving all hardcoded dark/light ternaries (dialogs, banners...).
        darkTheme = p.dark
        themePalette.bg = p.bg
        themePalette.surface = p.surface
        themePalette.elevated = p.elevated
        themePalette.elevatedHover = p.elevatedHover
        themePalette.input = p.input
        themePalette.text = p.text
        themePalette.muted = p.muted
        themePalette.subtle = p.subtle
        themePalette.border = p.border
        themePalette.primary = p.primary
        themePalette.primaryHover = p.primaryHover
        themePalette.danger = p.danger
        themePalette.success = p.success
        themePalette.warning = p.warning
        themePalette.errorBg = p.errorBg
        themePalette.errorText = p.errorText
        themePalette.shadow = p.shadow
        // DWM-native chrome (immersive dark-mode title bar, caption color, corner
        // antialiasing) paints ABOVE the QML scene, so it cannot dissolve with the
        // snapshot. It used to switch instantly on click while the content kept
        // dissolving ~450ms longer - the title bar visibly "finishing its animation
        // first" was the dark->light jank. Flipping it together with the palette
        // keeps every visible surface in sync (under the cover where possible).
        windowAppearanceController.applyTheme(appViewModel.effectiveTheme)
    }

    // One dissolve in flight: the grab token lets stale results from a superseded
    // toggle no-op, and the pending target guarantees the palette always ends up
    // applied even if the grab never completes.
    property int themePendingGrabToken: -1
    property var themePendingGrabTarget: null
    property var themePendingFlipPalette: null

    function themeCompletePendingGrab() {
        if (!themePendingGrabTarget)
            return
        const target = themePendingGrabTarget
        themePendingGrabTarget = null
        themePendingGrabToken = -1
        themeApplyPalette(target)
    }

    function themeAbortDissolve() {
        themePendingGrabToken = -1
        themePendingGrabTarget = null
        themeDissolveFallback.stop()
        themeDissolveFade.stop()
        themePaletteFlipTimer.stop()
        themeSnapshot.pendingReveal = false
        themeSnapshot.source = ""
        themeDissolveLayer.opacity = 0
        // A flip armed but not yet fired must still settle the palette to whatever
        // theme is requested now, so the aborted attempt cannot leave stale colors.
        if (themePendingFlipPalette) {
            themePendingFlipPalette = null
            themeApplyPalette(vmDarkTheme ? dark : light)
        }
    }

    function beginThemeDissolve() {
        themeDissolveFade.stop()
        themeSnapshot.pendingReveal = false
        themeSnapshot.source = ""
        themeDissolveLayer.opacity = 0
        themePendingGrabTarget = vmDarkTheme ? dark : light
        themeDissolveFallback.restart()
        // QML's own grabToImage cannot run on contentItem (no QML context there),
        // so the capture goes through ThemeSnapshotController (src/app).
        themePendingGrabToken = themeSnapshotController.grabContent(root.contentItem)
    }

    Connections {
        target: themeSnapshotController

        function onReady(token, url) {
            if (token !== root.themePendingGrabToken || !root.themePendingGrabTarget) {
                return
            }
            themeSnapshot.pendingTarget = root.themePendingGrabTarget
            root.themePendingGrabToken = -1
            root.themePendingGrabTarget = null
            themeDissolveFallback.stop()
            // Must flip before source assignment: the Ready branch in onStatusChanged
            // early-returns unless pendingReveal is set (this was lost in the rewire
            // to the C++ grab controller, freezing the screen on the old palette).
            themeSnapshot.pendingReveal = true
            themeSnapshot.source = url
            themeRevealFallback.restart()
        }

        function onFailed(token, reason) {
            if (token !== root.themePendingGrabToken) {
                return
            }
            console.warn("[theme-dissolve] snapshot unavailable (" + reason + "), switching instantly")
            themeDissolveFallback.stop()
            root.themeCompletePendingGrab()
        }
    }

    // Dissolve cover: a solid Rectangle in the *live* background color (catches any
    // transparent pixels of the grab) with the old-theme snapshot on top, fading out.
    // Lives above everything in the window overlay layer.
    //
    // It must NOT be toggled with `visible` while the snapshot loads: Image defers
    // decoding while its scene-graph visibility is false, so a hidden cover would
    // never reach Ready and every switch fell through to the instant-apply fallback
    // (observed as a long pause followed by a hard cut). Idle instead = opacity 0:
    // an opacity-0 item still loads its textures, contributes no pixels to grabs
    // (the offscreen buffer starts transparent), and a plain Rectangle with no
    // mouse handlers never consumes input, so it can stay visible permanently.
    Rectangle {
        id: themeDissolveLayer
        parent: Overlay.overlay
        anchors.fill: parent
        z: 100000
        color: theme.bg
        opacity: 0

        Image {
            id: themeSnapshot
            anchors.fill: parent
            fillMode: Image.Stretch
            // The grab result is served from a temp URL and decodes asynchronously;
            // hold the palette flip until Ready so the new theme never flashes first.
            property bool pendingReveal: false
            property var pendingTarget: null
            onStatusChanged: {
                if (!pendingReveal)
                    return
                if (status === Image.Ready) {
                    themeRevealFallback.stop()
                    pendingReveal = false
                    // Cover with the frozen old frame FIRST, flip the palette only
                    // after the snapshot has actually been presented. Applying the
                    // palette in the same turn as the cover lets the snapshot's big
                    // first texture upload miss the very frame the recolored UI
                    // paints - dark->light leaked 1-2 bright frames (a harsh white
                    // flash) before the stale snapshot landed on top, which also
                    // read as "the finished button animation replaying".
                    themeDissolveLayer.opacity = 1.0
                    root.themePendingFlipPalette = pendingTarget
                    themePaletteFlipTimer.restart()
                } else if (status === Image.Error) {
                    themeRevealFallback.stop()
                    console.warn("[theme-dissolve] snapshot decode failed, applying instantly")
                    pendingReveal = false
                    root.themeApplyPalette(pendingTarget)
                }
            }
        }
    }

    NumberAnimation {
        id: themeDissolveFade
        target: themeDissolveLayer
        property: "opacity"
        from: 1.0
        to: 0.0
        duration: root.themeMorphDuration
        // Linear on purpose: with In/Out easings the early frames barely differ from
        // the identical-to-screen snapshot, so the recolor visually bunches up at the
        // end and reads as "snappy" no matter how long the duration is.
        easing.type: Easing.Linear
        onFinished: themeSnapshot.source = ""
    }

    // Armed by the Ready branch; fires after the snapshot has been on screen for a
    // frame or two, performing the actual palette flip underneath the cover and
    // starting the dissolve.
    Timer {
        id: themePaletteFlipTimer
        interval: 50
        onTriggered: {
            if (!root.themePendingFlipPalette)
                return
            root.themeApplyPalette(root.themePendingFlipPalette)
            root.themePendingFlipPalette = null
            themeDissolveFade.restart()
        }
    }

    // Final guard: if the snapshot PNG never decodes (stalled async load), still
    // complete the theme switch.
    Timer {
        id: themeRevealFallback
        interval: 1200
        onTriggered: {
            if (!themeSnapshot.pendingReveal)
                return
            console.warn("[theme-dissolve] snapshot decode stalled, applying instantly")
            themeSnapshot.pendingReveal = false
            themeSnapshot.source = ""
            root.themeApplyPalette(themeSnapshot.pendingTarget)
        }
    }

    // Delay the page dissolve until the segmented-control thumb has finished sliding
    // (its Behavior is 200ms), so the click effect plays first and the page color
    // morph reads as a deliberate second beat.
    Timer {
        id: themeMorphKickoff
        interval: root.themeMorphDelayMs
        onTriggered: {
            root.beginThemeDissolve()
        }
    }

    // Safety net: if the grab never completes (occluded window, compositor hiccup),
    // still finish the theme switch instead of leaving the palette stale.
    Timer {
        id: themeDissolveFallback
        interval: 1200
        onTriggered: {
            console.warn("[theme-dissolve] grab timed out, applying instantly")
            root.themeCompletePendingGrab()
        }
    }

    // Arms the morph once startup has settled (the saved theme is restored
    // asynchronously by appViewModel.initialize()).
    Timer {
        id: themeMorphArmer
        interval: 800
        onTriggered: root.themeMorphArmed = true
    }

    onVmDarkThemeChanged: {
        if (!root.visible || !root.themeMorphArmed) {
            // Startup / pre-visible restore: instant, no animation.
            themeApplyPalette(vmDarkTheme ? dark : light)
            return
        }
        // Re-toggle at any point, including mid-dissolve: tear the current one down
        // (or invalidate an in-flight grab) and start a fresh dissolve from whatever
        // is on screen now.
        themeAbortDissolve()
        themeMorphKickoff.restart()
    }

    function t(key) {
        appViewModel.translationRevision
        return appViewModel.trText(key)
    }

    function formatDuration(seconds) {
        if (!Number.isFinite(seconds) || seconds <= 0) {
            return "0m"
        }
        var total = Math.floor(seconds)
        var hours = Math.floor(total / 3600)
        var minutes = Math.floor((total % 3600) / 60)
        if (hours <= 0) {
            return Math.max(1, minutes) + "m"
        }
        if (minutes <= 0) {
            return hours + "h"
        }
        return hours + "h " + minutes + "m"
    }

    function formatBytes(bytes) {
        if (!Number.isFinite(bytes) || bytes <= 0) {
            return "0 B"
        }
        var value = Number(bytes)
        var units = ["B", "KB", "MB", "GB", "TB"]
        var unit = 0
        while (value >= 1024 && unit < units.length - 1) {
            value = value / 1024
            unit += 1
        }
        return unit === 0 ? Math.round(value) + " " + units[unit] : value.toFixed(value >= 10 ? 1 : 2) + " " + units[unit]
    }

    function formatTrafficSplit(bytesIn, bytesOut) {
        return "↓ " + formatBytes(bytesIn) + "  ·  ↑ " + formatBytes(bytesOut)
    }

    function withAlpha(value, alpha) {
        // Most call sites pass a raw theme token, and `theme` is a plain JS object of *strings*
        // ("#4f8cff"), so `value.r` was undefined and Qt.rgba() silently produced black at the given
        // alpha - every theme tint (primary rings, hover plates, the caption reveal strip) rendered as
        // grey/black instead of its color. Coerce first: Qt.color() accepts strings and real colors.
        const color = Qt.color(value)
        return Qt.rgba(color.r, color.g, color.b, alpha)
    }

    function copyTsslRows(rows) {
        var copied = []
        for (var index = 0; index < rows.length; ++index)
            copied.push(Number(rows[index]))
        return copied
    }

    function isTsslRowSelected(row) {
        return selectedTsslRowSet[row] === true
    }

    function setTsslRows(rows) {
        var copied = copyTsslRows(rows)
        var lookup = ({})
        for (var index = 0; index < copied.length; ++index)
            lookup[copied[index]] = true
        selectedTsslRowSet = lookup
        selectedTsslRows = copied
    }

    function setTsslRowSelected(row, selected) {
        var updated = copyTsslRows(selectedTsslRows)
        var position = updated.indexOf(row)
        if (selected && position < 0) {
            updated.push(row)
            updated.sort(function(left, right) { return left - right })
        } else if (!selected && position >= 0) {
            updated.splice(position, 1)
        }
        setTsslRows(updated)
    }

    function clearTsslBatchSelection() {
        selectedTsslRowSet = ({})
        selectedTsslRows = []
    }

    function showErrorDialog() {
        if (appViewModel.errorMessage.length > 0 && !errorDialog.visible) {
            errorDialog.open()
        }
    }

    function showTsslOperationNotice(message, warning) {
        if (!message || message.length === 0) {
            return
        }
        tsslOperationNotice.message = message
        tsslOperationNotice.warning = warning
        if (!tsslOperationNotice.visible) {
            tsslOperationNotice.open()
        }
        tsslOperationNoticeTimer.restart()
    }

    function serviceAccentColor(serviceType) {
        switch (String(serviceType).toLowerCase()) {
        case "emby":
            return Qt.rgba(0.322, 0.710, 0.294, 1.0)
        case "jellyfin":
            return Qt.rgba(0.608, 0.427, 1.0, 1.0)
        case "navidrome":
            return darkTheme ? "#FF526F" : "#DB2650"
        case "webdav":
            return Qt.rgba(0.184, 0.561, 1.0, 1.0)
        case "iptv":
            return Qt.rgba(1.0, 0.478, 0.239, 1.0)
        case "local":
            return Qt.rgba(0.180, 0.745, 0.690, 1.0)
        case "link":
            return Qt.rgba(0.376, 0.506, 0.941, 1.0)
        case "history":
        case "globalhistory":
            return Qt.rgba(0.910, 0.620, 0.220, 1.0)
        case "m3u8s":
            return Qt.rgba(0.055, 0.627, 0.447, 1.0)
        case "restore":
            return Qt.rgba(0.337, 0.553, 0.910, 1.0)
        default:
            return Qt.rgba(0.392, 0.455, 0.545, 1.0)
        }
    }

    function openServiceFromCard(sourceCard, openAction) {
        serviceTransitionOverlay.openFromCard(sourceCard)
        // Built-in pages retain the original timing: navigation starts on the
        // click while the card geometry expands over the new page.  Their
        // potentially expensive indexes are already deferred/asynchronous in
        // the ViewModel.
        openAction()
    }

    // Media-card equivalent of openServiceFromCard(): the same grow-to-full-
    // window transition, but sourced from a poster (artwork fills the growing
    // surface instead of the brand tile). Used by the continue-watching rails
    // so opening an item expands outward from its thumbnail.
    function openMediaCardFromCard(sourcePoster, title, subtitle, openAction) {
        serviceTransitionOverlay.openFromPoster(sourcePoster, title, subtitle)
        openAction()
    }

    function prepareExternalServiceFromCard(sourceCard, openAction) {
        if (appViewModel.loading) {
            return
        }
        var animated = serviceTransitionOverlay.prepareFromCard(sourceCard)
        openAction()
        if (!animated) {
            appViewModel.serviceCardTransitionCanceled()
        }
    }

    function formatHistoryDate(value) {
        if (!value || value.length < 10) {
            return value
        }
        return value.substring(5, 10)
    }

    function formatPlaybackTime(seconds) {
        if (!Number.isFinite(seconds) || seconds < 0) {
            return "0:00"
        }
        var total = Math.floor(seconds)
        var hours = Math.floor(total / 3600)
        var minutes = Math.floor((total % 3600) / 60)
        var remainingSeconds = total % 60
        var minuteText = hours > 0 && minutes < 10 ? "0" + minutes : String(minutes)
        var secondText = remainingSeconds < 10 ? "0" + remainingSeconds : String(remainingSeconds)
        return hours > 0 ? hours + ":" + minuteText + ":" + secondText : minuteText + ":" + secondText
    }

    function enterPlayerFullscreen() {
        playerImmersive = true
        root.showFullScreen()
    }

    function exitPlayerFullscreen() {
        playerImmersive = false
        if (root.visibility === Window.FullScreen) {
            root.showNormal()
        }
    }

    Component.onCompleted: {
        appViewModel.attachFileDialogWindow(root)
        trayController.attachWindow(root)
        windowAppearanceController.attachWindow(root)
        // Snap the live palette (and DWM chrome) to the startup theme before the
        // first paint; the morph stays unarmed for ~800ms so async settings
        // restore is also instant.
        themeApplyPalette(vmDarkTheme ? dark : light)
        themeMorphArmer.restart()
        root.visible = true
        appViewModel.initialize()
        Qt.callLater(root.showErrorDialog)
    }

    onClosing: function(close) {
        if (appViewModel.minimizeToTray && trayController.trayAvailable) {
            close.accepted = false
            trayController.hideToTray()
        }
    }

    onVisibilityChanged: {
        if (root.visibility === Window.FullScreen) {
            windowControlsRevealTimer.stop()
            windowControlsHideTimer.stop()
            root.windowControlsRevealed = false
        }
    }

    Connections {
        target: appViewModel

        function onCurrentViewChanged() {
            audioMotion.syncView()
            if (appViewModel.currentView !== "player" && root.playerImmersive) {
                root.exitPlayerFullscreen()
            }
            if (appViewModel.currentView === "services") {
                serviceTransitionOverlay.closeToCard()
            } else {
                serviceTransitionOverlay.releasePrepared()
                serviceTransitionOverlay.maybeOpenPrepared()
            }
        }

        function onExternalSubtitleSelected(file) {
            playerPageInstance.loadExternalSubtitle(file)
        }

        function onExternalSubtitleSelectionCanceled() {
            if (appViewModel.currentView === "player") {
                playerPageInstance.revealControls()
            }
        }

        function onLoadingChanged() {
            serviceTransitionOverlay.maybeOpenPrepared()
        }

        function onPasswordRequired(serviceName, username) {
            serviceTransitionOverlay.closeToCard()
            passwordDialog.serviceName = serviceName
            passwordDialog.username = username
            passwordDialog.password = ""
            passwordDialog.open()
        }

        function onEffectiveThemeChanged() {
            // Native DWM chrome follows the palette now (themeApplyPalette), so the
            // title bar and the QML scene always flip on the same frame.
        }

        function onPageTransitionsEnabledChanged() {
            if (!appViewModel.pageTransitionsEnabled) {
                audioMotion.syncView()
                pageStack.resetTransition()
                serviceTransitionOverlay.cancelTransition()
                appViewModel.serviceCardTransitionCanceled()
            }
        }

        function onWebDavAudioPlaybackChanged() {
            if (!appViewModel.webDavAudioPlaybackActive) audioMotion.syncView()
        }

        function onDownloadSpaceWarningRequested(title, message) {
            root.downloadWarningTitle = title
            root.downloadWarningMessage = message
            downloadWarningDialog.open()
        }

        function onFfmpegCapabilityChanged() {
            if (appViewModel.ffmpegWarningVisible && !ffmpegWarningDialog.visible) {
                ffmpegWarningDialog.open()
            } else if (!appViewModel.ffmpegWarningVisible && ffmpegWarningDialog.visible) {
                ffmpegWarningDialog.close()
            }
        }

        function onTsslOperationNoticeRequested(message, warning) {
            root.showTsslOperationNotice(message, warning)
        }

        function onMissedScheduledPlaybackTasksChanged() {
            if (appViewModel.missedScheduledPlaybackPromptVisible) {
                if (!missedScheduleNotification.visible) {
                    missedScheduleNotification.open()
                }
            } else if (missedScheduleNotification.visible) {
                missedScheduleNotification.close()
            }
        }

        function onErrorMessageChanged() {
            if (appViewModel.currentView === "services"
                    && appViewModel.errorMessage.length > 0
                    && (serviceTransitionOverlay.visible || serviceTransitionOverlay.holdOpen)) {
                serviceTransitionOverlay.closeToCard()
            }
            if (appViewModel.errorMessage.length > 0) {
                root.showErrorDialog()
            } else if (errorDialog.visible) {
                errorDialog.close()
            }
        }
    }

    ModernDialog {
        id: errorDialog
        property bool detailsExpanded: false
        property bool detailsCopied: false
        title: appViewModel.errorTitle
        standardButtons: Dialog.Ok
        width: Math.min(root.width - 64, 600)
        height: Math.min(root.height - 48, detailsExpanded ? 560 : 360)
        transformOrigin: Item.Center

        onOpened: {
            detailsExpanded = false
            detailsCopied = false
        }

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: 220; easing.type: Easing.OutBack }
            }
        }

        exit: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120; easing.type: Easing.InCubic }
                NumberAnimation { property: "scale"; from: 1; to: 0.97; duration: 120; easing.type: Easing.InCubic }
            }
        }

    ColumnLayout {
            width: parent.width
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 42
                    radius: 21
                    color: root.withAlpha(theme.danger, 0.15)
                    border.color: root.withAlpha(theme.danger, 0.48)

                    Label {
                        anchors.centerIn: parent
                        text: "!"
                        color: theme.danger
                        font.pixelSize: 22
                        font.bold: true
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3

                    Label {
                        Layout.fillWidth: true
                        text: appViewModel.errorSummary
                        color: theme.text
                        font.pixelSize: 15
                        font.bold: true
                        wrapMode: Text.WordWrap
                    }

                    MutedText {
                        Layout.fillWidth: true
                        text: appViewModel.errorHint
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: errorDialog.detailsExpanded
                implicitHeight: errorDialog.detailsExpanded ? 230 : 52
                radius: 9
                color: theme.errorBg
                border.color: root.withAlpha(theme.danger, 0.42)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        implicitHeight: 32

                        Label {
                            Layout.fillWidth: true
                            text: t("error.details")
                            color: theme.errorText
                            font.bold: true
                        }

                        ModernButton {
                            visible: appViewModel.errorDetailsAvailable
                            text: errorDialog.detailsCopied ? t("error.detailsCopied") : t("error.copyDetails")
                            implicitHeight: 30
                            onClicked: {
                                appViewModel.copyCurrentErrorDetails()
                                errorDialog.detailsCopied = true
                                copyFeedbackTimer.restart()
                            }
                        }

                        IconButton {
                            visible: appViewModel.errorDetailsAvailable
                            text: errorDialog.detailsExpanded ? "-" : "+"
                            onClicked: errorDialog.detailsExpanded = !errorDialog.detailsExpanded
                        }
                    }

                    Flickable {
                        visible: errorDialog.detailsExpanded && appViewModel.errorDetailsAvailable
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: width
                        contentHeight: errorDetailsText.implicitHeight

                        TextEdit {
                            id: errorDetailsText
                            width: parent.width
                            readOnly: true
                            selectByMouse: true
                            text: appViewModel.errorDetails
                            color: theme.errorText
                            wrapMode: TextEdit.Wrap
                            font.family: root.font.family
                            font.pixelSize: 12
                        }
                    }
                }
            }
        }

        onAccepted: appViewModel.clearError()
        onRejected: appViewModel.clearError()

        Timer {
            id: copyFeedbackTimer
            interval: 1600
            onTriggered: errorDialog.detailsCopied = false
        }
    }

    Popup {
        id: tsslOperationNotice
        property string message: ""
        property bool warning: false
        readonly property real safeMargin: 24
        readonly property real naturalHeight: tsslOperationNoticeContent.implicitHeight
            + topPadding + bottomPadding

        parent: Overlay.overlay
        width: Math.min(420, parent.width - safeMargin * 2)
        height: naturalHeight
        x: Math.round(Math.max(safeMargin, parent.width - width - safeMargin))
        y: Math.round(Math.max(safeMargin, parent.height - height - safeMargin))
        padding: 14
        modal: false
        focus: false
        closePolicy: Popup.NoAutoClose
        transformOrigin: Item.BottomRight
        z: 1100

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: 190; easing.type: Easing.OutBack }
            }
        }

        exit: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120; easing.type: Easing.InCubic }
                NumberAnimation { property: "scale"; from: 1; to: 0.98; duration: 120; easing.type: Easing.InCubic }
            }
        }

        background: Rectangle {
            radius: 13
            color: theme.surface
            border.width: 1
            border.color: root.withAlpha(tsslOperationNotice.warning
                ? theme.warning : theme.success, 0.72)

            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 4
                radius: 2
                color: tsslOperationNotice.warning ? theme.warning : theme.success
            }
        }

        contentItem: RowLayout {
            id: tsslOperationNoticeContent
            spacing: 12

            Rectangle {
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                radius: 16
                color: root.withAlpha(tsslOperationNotice.warning
                    ? theme.warning : theme.success, 0.16)

                Label {
                    anchors.centerIn: parent
                    text: tsslOperationNotice.warning ? "!" : "✓"
                    color: tsslOperationNotice.warning ? theme.warning : theme.success
                    font.pixelSize: 17
                    font.bold: true
                }
            }

            Label {
                Layout.fillWidth: true
                text: tsslOperationNotice.message
                color: theme.text
                font.pixelSize: 14
                font.bold: true
                wrapMode: Text.WordWrap
            }
        }

        Timer {
            id: tsslOperationNoticeTimer
            interval: 3000
            repeat: false
            onTriggered: tsslOperationNotice.close()
        }
    }

    Popup {
        id: missedScheduleNotification
        readonly property real safeMargin: 24
        readonly property real naturalHeight: notificationContent.implicitHeight + topPadding + bottomPadding

        parent: Overlay.overlay
        width: Math.min(440, parent.width - safeMargin * 2)
        height: Math.min(naturalHeight, parent.height - safeMargin * 2)
        x: Math.round(Math.max(safeMargin, parent.width - width - safeMargin))
        y: Math.round(Math.max(safeMargin, parent.height - height - safeMargin))
        margins: safeMargin
        padding: 18
        clip: true
        modal: false
        focus: false
        closePolicy: Popup.NoAutoClose
        transformOrigin: Item.BottomRight
        z: 1000

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 180; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: 220; easing.type: Easing.OutBack }
            }
        }

        exit: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 130; easing.type: Easing.InCubic }
                NumberAnimation { property: "scale"; from: 1; to: 0.98; duration: 130; easing.type: Easing.InCubic }
            }
        }

        background: Rectangle {
            radius: 14
            color: theme.surface
            border.width: 1
            border.color: root.withAlpha(theme.warning, 0.72)

            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 4
                radius: 2
                color: theme.warning
            }
        }

        contentItem: ColumnLayout {
            id: notificationContent
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 36
                    radius: 18
                    color: root.withAlpha(theme.warning, 0.16)
                    border.color: root.withAlpha(theme.warning, 0.5)

                    Label {
                        anchors.centerIn: parent
                        text: "!"
                        color: theme.warning
                        font.pixelSize: 19
                        font.bold: true
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: t("schedule.missedTitle")
                        color: theme.text
                        font.pixelSize: 16
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    MutedText {
                        Layout.fillWidth: true
                        text: appViewModel.missedScheduledPlaybackTaskCount + " " + t("nav.scheduledTasks")
                        elide: Text.ElideRight
                    }
                }
            }

            BodyText {
                Layout.fillWidth: true
                text: appViewModel.missedScheduledPlaybackMessage
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                elide: Text.ElideRight
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Item { Layout.fillWidth: true }

                ModernButton {
                    text: t("schedule.missedIgnore")
                    onClicked: appViewModel.resolveMissedScheduledPlaybackTasks(false)
                }

                ModernButton {
                    text: t("schedule.missedRun")
                    onClicked: appViewModel.resolveMissedScheduledPlaybackTasks(true)
                }
            }
        }
    }

    ModernDialog {
        id: webDavNewFolderDialog
        property string parentPath: ""
        title: t("webdav.newFolder")
        width: Math.min(root.width - 64, 420)

        ColumnLayout {
            width: parent.width
            spacing: 12

            MutedText {
                Layout.fillWidth: true
                text: webDavNewFolderDialog.parentPath
                elide: Text.ElideMiddle
            }

            ModernTextField {
                id: webDavFolderNameField
                Layout.fillWidth: true
                placeholderText: t("webdav.folderName")
                onAccepted: {
                    if (text.trim().length > 0) webDavNewFolderDialog.accept()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Item { Layout.fillWidth: true }
                ModernButton {
                    text: t("action.cancel")
                    onClicked: webDavNewFolderDialog.reject()
                }
                ModernButton {
                    text: t("webdav.createFolder")
                    enabled: webDavFolderNameField.text.trim().length > 0
                    onClicked: webDavNewFolderDialog.accept()
                }
            }
        }

        onOpened: {
            parentPath = appViewModel.webDavCurrentPath
            webDavFolderNameField.text = ""
            webDavFolderNameField.forceActiveFocus()
        }
        onAccepted: appViewModel.createWebDavFolder(webDavFolderNameField.text)

        Connections {
            target: appViewModel
            function onCurrentViewChanged() {
                if (appViewModel.currentView !== "webdav") webDavNewFolderDialog.close()
            }
            function onCurrentServerChanged() { webDavNewFolderDialog.close() }
            function onWebDavCurrentPathChanged() {
                if (appViewModel.webDavCurrentPath !== webDavNewFolderDialog.parentPath)
                    webDavNewFolderDialog.close()
            }
        }
    }

    ModernDialog {
        id: passwordDialog
        property string serviceName: ""
        property string username: ""
        property string password: ""
        title: t("dialog.passwordTitle")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 420)

        ColumnLayout {
            width: parent.width
            spacing: 12

            BodyText {
                Layout.fillWidth: true
                text: passwordDialog.serviceName + " · " + passwordDialog.username
                elide: Text.ElideRight
            }

            ModernTextField {
                id: passwordField
                Layout.fillWidth: true
                placeholderText: t("form.password")
                echoMode: TextInput.Password
                text: passwordDialog.password
                onTextChanged: passwordDialog.password = text
                onAccepted: passwordDialog.accept()
            }
        }

        onOpened: passwordField.forceActiveFocus()
        onAccepted: appViewModel.loginSelectedService(passwordDialog.password)
        onRejected: appViewModel.cancelPendingHistoryReplay()
    }

    ModernDialog {
        id: privacyPinDialog
        property string pin: ""
        title: t("privacy.pinTitle")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 380)

        // Same blurred backdrop as the service dialog, a touch stronger so the
        // PIN gate reads as blocking.
        Overlay.modal: DialogBackdropBlur {
            dimOpacity: darkTheme ? 0.45 : 0.20
        }

        // Pop in with a short overshoot, matching the service dialog.
        enter: Transition {
            ParallelAnimation {
                OpacityAnimator { target: privacyPinDialog.contentItem.parent; from: 0; to: 1; duration: 140; easing.type: Easing.OutCubic }
                ScaleAnimator { target: privacyPinDialog.contentItem.parent; from: 0.86; to: 1; duration: 260; easing.type: Easing.OutBack }
            }
        }

        exit: Transition {
            ParallelAnimation {
                OpacityAnimator { target: privacyPinDialog.contentItem.parent; from: 1; to: 0; duration: 110; easing.type: Easing.InCubic }
                ScaleAnimator { target: privacyPinDialog.contentItem.parent; from: 1; to: 0.94; duration: 110; easing.type: Easing.InCubic }
            }
        }

        PinEntryField {
            id: privacyPinField
            width: parent.width
            placeholderText: t("privacy.pinPlaceholder")
            text: privacyPinDialog.pin
            onTextChanged: privacyPinDialog.pin = text
            onAccepted: privacyPinDialog.accept()
        }

        onOpened: privacyPinField.forceActiveFocus()
        onAccepted: {
            appViewModel.unlockPrivacyMode(privacyPinDialog.pin)
            privacyPinDialog.pin = ""
        }
        onRejected: privacyPinDialog.pin = ""
    }

    ModernDialog {
        id: privacyCardsDialog
        title: t("privacy.editorTitle")
        standardButtons: Dialog.Ok
        width: Math.min(root.width - 64, 620)
        height: Math.min(root.height - 96, 560)

        ColumnLayout {
            width: parent.width
            spacing: 12

            MutedText {
                Layout.fillWidth: true
                text: t("privacy.editorHint")
                wrapMode: Text.WordWrap
            }

            ListView {
                id: privacyCardsList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(120, Math.min(380, appViewModel.privacyCards.count * 62 + 6))
                clip: true
                spacing: 8
                model: appViewModel.privacyCards
                cacheBuffer: 200
                reuseItems: true
                pixelAligned: true

                delegate: Rectangle {
                    width: privacyCardsList.width
                    height: 56
                    radius: 10
                    color: privacyRowMouse.containsMouse ? theme.elevatedHover : theme.elevated
                    border.color: theme.border

                    MouseArea {
                        id: privacyRowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: privacyCardCheck.checked = !privacyCardCheck.checked
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12

                        ModernCheckBox {
                            id: privacyCardCheck
                            checked: model.privateMode
                            onToggled: appViewModel.setPrivacyCardPrivate(index, checked)
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                Layout.fillWidth: true
                                text: model.name
                                color: theme.text
                                font.pixelSize: 15
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: model.serviceType === "IPTV"
                                    ? model.serviceType
                                    : model.serviceType + " · " + (model.host.length > 0 ? model.host : model.baseUrl)
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }

        onOpened: appViewModel.refreshPrivacyCards()
    }

    Dialog {
        id: serviceDialog
        modal: true
        anchors.centerIn: parent
        padding: 0
        width: Math.min(root.width - 64, 540)
        standardButtons: Dialog.Save | Dialog.Cancel

        // Service-type accent tint that recolors the underline beneath the
        // dialog title as the user switches between Emby / Jellyfin / IPTV /
        // WebDAV.
        readonly property color accent: root.serviceAccentColor(appViewModel.serviceType)

        // Slide transition state machine. Clicking a type chip only freezes the
        // outgoing form's type and starts the slide; the state is committed when
        // the animation actually finishes, so the forms never get rebound
        // mid-flight.
        readonly property var typeOrder: ["Emby", "Jellyfin", "Navidrome", "IPTV", "WebDAV"]
        // Type the incoming form is showing right now.
        property string displayedType: appViewModel.serviceType
        // Type frozen on the form that is sliding out; empty while idle.
        property string exitingType: ""

        function switchServiceType(nextType) {
            if (nextType === appViewModel.serviceType) {
                return
            }
            appViewModel.serviceType = nextType
            // Direction follows the chip order: picking a type further right in
            // the row slides the old form out to the left and flies the new one
            // in from the right (and vice versa).
            var oldIndex = typeOrder.indexOf(displayedType)
            var newIndex = typeOrder.indexOf(nextType)
            serviceFormViewport.slideDirection = newIndex >= oldIndex ? 1 : -1
            exitingType = displayedType
            displayedType = nextType
            serviceFormViewport.startTransition()
        }

        onOpened: {
            displayedType = appViewModel.serviceType
            exitingType = ""
        }

        // Dialog palette follows the app theme. Dark mode keeps the near-black
        // card with dark-grey inputs; light mode swaps to a white card with
        // light-grey inputs so nothing in the dialog renders white-on-white.
        readonly property color dialogBg: darkTheme ? "#101114" : "#ffffff"
        readonly property color dialogInput: darkTheme ? "#26282e" : "#f4f6fa"
        readonly property color dialogBorder: darkTheme ? "#3a3d44" : "#dfe4ec"
        readonly property color dialogText: darkTheme ? "#f4f7fb" : "#151922"

        Overlay.modal: Item {}

        // Pop open with a short overshoot instead of a flat fade, so the dialog
        // reads as something the button threw up.
        enter: Transition {
            ParallelAnimation {
                OpacityAnimator { target: serviceDialog.contentItem.parent; from: 0; to: 1; duration: 140; easing.type: Easing.OutCubic }
                ScaleAnimator { target: serviceDialog.contentItem.parent; from: 0.86; to: 1; duration: 260; easing.type: Easing.OutBack }
            }
        }

        exit: Transition {
            ParallelAnimation {
                OpacityAnimator { target: serviceDialog.contentItem.parent; from: 1; to: 0; duration: 110; easing.type: Easing.InCubic }
                ScaleAnimator { target: serviceDialog.contentItem.parent; from: 1; to: 0.94; duration: 110; easing.type: Easing.InCubic }
            }
        }

        background: Item {
            Rectangle {
                id: serviceDialogCard
                anchors.fill: parent
                radius: 14
                color: serviceDialog.dialogBg
                border.color: serviceDialog.dialogBorder
                clip: true

                // Watermark of the selected service's brand mark in the
                // bottom-right corner, lit by a soft accent halo. The halo is
                // an oversized canvas centered on the mark itself, so the glow
                // always reads as a pool around the icon no matter where the
                // mark sits; the card's clip trims the overflow.
                Canvas {
                    id: serviceDialogWatermarkGlow
                    anchors.centerIn: serviceDialogWatermarkIcon
                    width: 340
                    height: 340
                    opacity: 0.9
                    property color glowColor: serviceDialog.accent
                    property bool nightMode: darkTheme

                    onPaint: {
                        var context = getContext("2d")
                        context.setTransform(1, 0, 0, 1, 0, 0)
                        context.clearRect(0, 0, width, height)
                        var pool = context.createRadialGradient(
                            width / 2, height / 2, 12,
                            width / 2, height / 2, 186)
                        var c = serviceDialog.accent
                        // The accent pool needs to be gentler on white, which
                        // otherwise takes on a heavy coloured cast.
                        var peak = darkTheme ? 0.40 : 0.20
                        var mid = darkTheme ? 0.16 : 0.08
                        pool.addColorStop(0.0, Qt.rgba(c.r, c.g, c.b, peak))
                        pool.addColorStop(0.42, Qt.rgba(c.r, c.g, c.b, mid))
                        pool.addColorStop(1.0, Qt.rgba(c.r, c.g, c.b, 0.0))
                        context.fillStyle = pool
                        context.fillRect(0, 0, width, height)
                    }

                    onGlowColorChanged: requestPaint()
                    onNightModeChanged: requestPaint()

                    Behavior on opacity { NumberAnimation { duration: 180 } }
                }

                ServiceTypeIcon {
                    id: serviceDialogWatermarkIcon
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: 46
                    anchors.bottomMargin: 40
                    width: 96
                    height: 96
                    markMode: true
                    glyphRatio: 0.92
                    glyphColor: serviceDialog.accent
                    serviceType: serviceDialog.displayedType
                    opacity: darkTheme ? 0.26 : 0.18

                    Behavior on opacity { NumberAnimation { duration: 180 } }
                }
            }
        }

        header: Item {
            implicitHeight: 64

            Label {
                id: serviceDialogTitle
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.leftMargin: 22
                text: t("dialog.serviceTitle") + "  ·  " + serviceDialog.displayedType
                color: serviceDialog.dialogText
                font.pixelSize: 18
                font.bold: true
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            // Accent underline beneath the title text, tinted by the selected
            // service type.
            Rectangle {
                anchors.left: serviceDialogTitle.left
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                width: serviceDialogTitle.implicitWidth
                height: 3
                radius: 1.5
                color: serviceDialog.accent

                Behavior on color { ColorAnimation { duration: 160 } }
            }
        }

        contentItem: ColumnLayout {
            spacing: 16

            Item { Layout.preferredHeight: 8 }

            // Segmented service-type selector - brand glyphs instead of text labels.
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 22
                Layout.rightMargin: 22
                spacing: 10

                Repeater {
                    model: serviceDialog.typeOrder

                    delegate: Button {
                        id: serviceTypeChip
                        required property string modelData
                        readonly property bool selected: appViewModel.serviceType === modelData
                        readonly property color chipAccent: root.serviceAccentColor(modelData)

                        Layout.fillWidth: true
                        implicitHeight: 52
                        hoverEnabled: true
                        Accessible.name: modelData
                        ToolTip.visible: hovered
                        ToolTip.text: modelData
                        ToolTip.delay: 250
                        onClicked: serviceDialog.switchServiceType(modelData)

                        contentItem: Item {
                            // "mark" mode paints the brand glyph in its own colour on a
                            // transparent background; white when the chip is selected.
                            Item {
                                anchors.centerIn: parent
                                width: 34
                                height: 34
                                opacity: serviceTypeChip.selected ? 0 : 1
                                scale: serviceTypeChip.selected ? 0.82 : 1

                                ServiceTypeIcon {
                                    anchors.fill: parent
                                    markMode: true
                                    serviceType: serviceTypeChip.modelData
                                    glyphRatio: 0.95
                                }

                                Behavior on opacity { NumberAnimation { duration: 120 } }
                                Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                            }

                            Item {
                                anchors.centerIn: parent
                                width: 34
                                height: 34
                                opacity: serviceTypeChip.selected ? 1 : 0
                                scale: serviceTypeChip.selected ? 1 : 0.82

                                ServiceTypeIcon {
                                    anchors.fill: parent
                                    markMode: true
                                    serviceType: serviceTypeChip.modelData
                                    glyphColor: "#ffffff"
                                    glyphRatio: 0.95
                                }

                                Behavior on opacity { NumberAnimation { duration: 120 } }
                                Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                            }
                        }

                        background: Rectangle {
                            radius: theme.controlRadius
                            color: serviceTypeChip.selected
                                ? serviceTypeChip.chipAccent
                                : serviceTypeChip.hovered
                                    ? root.withAlpha(serviceTypeChip.chipAccent, darkTheme ? 0.16 : 0.09)
                                    : serviceDialog.dialogInput
                            border.width: serviceTypeChip.visualFocus ? 2 : 1
                            border.color: serviceTypeChip.visualFocus ? theme.text : serviceTypeChip.selected
                                ? serviceTypeChip.chipAccent
                                : serviceTypeChip.hovered
                                    ? serviceTypeChip.chipAccent
                                    : serviceDialog.dialogBorder

                            Behavior on color { ColorAnimation { duration: 120 } }
                            Behavior on border.color { ColorAnimation { duration: 120 } }
                        }
                    }
                }
            }

            // Form fields in a plain fixed-height viewport. The height is
            // fixed so the dialog keeps the same size for every service type;
            // switching types slides the outgoing form out to one side while
            // the incoming form flies in from the other side. No card chrome
            // here - the input fields carry the structure on their own.
            Item {
                Layout.fillWidth: true
                Layout.leftMargin: 22
                Layout.rightMargin: 22
                Layout.preferredHeight: 300
                clip: true

                Item {
                    id: serviceFormViewport
                    anchors.fill: parent
                    // true while the slide runs. The incoming form's resting opacity
                    // is 1 and its resting x is 0, so releasing this flag right when
                    // the slide ends leaves both properties at exactly the values the
                    // animation finished on - no snap, no extra reset frame needed.
                    property bool transitioning: false
                    // +1 slides the outgoing form left and flies the incoming form
                    // in from the right; -1 runs the reverse.
                    property int slideDirection: 1
                    // Horizontal travel distance for the fly-out / fly-in, scaled to
                    // the viewport but capped so wide dialogs stay snappy.
                    readonly property real slideDistance: Math.min(width * 0.4, 180)

                    function startTransition() {
                        transitioning = true
                        serviceFormSlide.restart()
                    }

                    function finishTransition() {
                        transitioning = false
                        serviceDialog.exitingType = ""
                    }

                    // Outgoing form, frozen at the type the user just left.
                    // The slide distance is applied through a Translate transform
                    // because anchors.fill owns the x coordinate and would reset
                    // any direct x animation back to 0.
                    ServiceDialogForm {
                        id: serviceOutgoingForm
                        anchors.fill: parent
                        formType: serviceDialog.exitingType
                        visible: formType.length > 0
                        opacity: 0
                        transform: Translate { id: serviceOutgoingSlide }
                    }

                    // Incoming form, showing the newly selected type.
                    ServiceDialogForm {
                        id: serviceIncomingForm
                        anchors.fill: parent
                        formType: serviceDialog.displayedType
                        opacity: serviceFormViewport.transitioning ? 0 : 1
                        transform: Translate {
                            id: serviceIncomingSlide
                            x: serviceFormViewport.transitioning
                                ? serviceFormViewport.slideDirection * serviceFormViewport.slideDistance
                                : 0
                        }
                    }

                    // Parallel slide: the outgoing form flies out to one side while
                    // fading, the incoming form flies in from the opposite side. The
                    // card above clips both forms so they never paint outside it.
                    // Committing the state on finish leaves opacity/Translate.x at
                    // exactly the resting binding values, so the hand-back is
                    // seamless.
                    ParallelAnimation {
                        id: serviceFormSlide
                        NumberAnimation {
                            target: serviceOutgoingSlide
                            property: "x"
                            from: 0
                            to: -serviceFormViewport.slideDirection * serviceFormViewport.slideDistance
                            duration: 230
                            easing.type: Easing.InCubic
                        }
                        NumberAnimation {
                            target: serviceOutgoingForm
                            property: "opacity"
                            from: 1
                            to: 0
                            duration: 180
                            easing.type: Easing.InCubic
                        }
                        NumberAnimation {
                            target: serviceIncomingSlide
                            property: "x"
                            from: serviceFormViewport.slideDirection * serviceFormViewport.slideDistance
                            to: 0
                            duration: 260
                            easing.type: Easing.OutCubic
                        }
                        NumberAnimation {
                            target: serviceIncomingForm
                            property: "opacity"
                            from: 0
                            to: 1
                            duration: 220
                            easing.type: Easing.OutCubic
                        }
                        onFinished: serviceFormViewport.finishTransition()
                    }
                }
            }

            Item { Layout.preferredHeight: 4 }
        }

        footer: DialogButtonBox {
            standardButtons: serviceDialog.standardButtons
            alignment: Qt.AlignRight
            spacing: 10
            padding: 22
            topPadding: 8
            background: Item {}
            delegate: DialogAction { acceptCaption: t("action.save") }
        }

        onAccepted: appViewModel.saveServiceCard()
    }

    ModernDialog {
        id: downloadWarningDialog
        title: root.downloadWarningTitle
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 520)

        BodyText {
            width: parent.width
            text: root.downloadWarningMessage
            wrapMode: Text.WordWrap
        }

        onAccepted: appViewModel.acceptPendingDownloadWarning(true)
        onRejected: appViewModel.acceptPendingDownloadWarning(false)
    }

    // Startup FFmpeg capability warning (方案 B): the C++ probe answers once
    // per launch; this dialog is the only presentation of its result.
    ModernDialog {
        id: ffmpegWarningDialog
        title: t("m3u8s.ffmpegWarning.title")
        standardButtons: Dialog.Ok
        width: Math.min(root.width - 64, 540)

        ColumnLayout {
            width: parent.width
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38
                    radius: 19
                    color: root.withAlpha(theme.warning, darkTheme ? 0.18 : 0.12)
                    border.color: root.withAlpha(theme.warning, 0.55)

                    Label {
                        anchors.centerIn: parent
                        text: "!"
                        color: theme.warning
                        font.pixelSize: 20
                        font.bold: true
                    }
                }

                BodyText {
                    Layout.fillWidth: true
                    text: t("m3u8s.ffmpegWarning.intro")
                    wrapMode: Text.WordWrap
                }
            }

            Rectangle {
                Layout.fillWidth: true
                radius: 8
                color: theme.input
                border.color: theme.border
                implicitHeight: ffmpegWarningDetail.implicitHeight + 20

                MutedText {
                    id: ffmpegWarningDetail
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 10
                    text: t("m3u8s.ffmpegWarning.reason").arg(appViewModel.ffmpegCapabilityDetail)
                    font.family: "monospace"
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                    elide: Text.ElideMiddle
                    maximumLineCount: 2
                }
            }

            MutedText {
                Layout.fillWidth: true
                text: t("m3u8s.ffmpegWarning.requirement")
                wrapMode: Text.WordWrap
            }

            MutedText {
                Layout.fillWidth: true
                text: t("m3u8s.ffmpegWarning.action")
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true

                ModernButton {
                    text: t("m3u8s.ffmpegWarning.download")
                    onClicked: Qt.openUrlExternally("https://ffmpeg.org/download.html")
                }

                Item { Layout.fillWidth: true }
            }
        }

        onAccepted: appViewModel.acknowledgeFfmpegWarning()
        onRejected: appViewModel.acknowledgeFfmpegWarning()
    }

    ModernDialog {
        id: deleteDialog
        destructive: true
        title: t("dialog.deleteTitle")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 460)

        ColumnLayout {
            width: parent.width
            spacing: 12

            BodyText {
                Layout.fillWidth: true
                text: t("dialog.deletePrompt")
                wrapMode: Text.WordWrap
            }

            ModernCheckBox {
                id: deleteLocalDataCheck
                text: t("dialog.deleteLocalData")
                checked: true
            }
        }

        onAccepted: {
            appViewModel.deleteServiceCard(root.pendingDeleteRow, deleteLocalDataCheck.checked)
            root.pendingDeleteRow = -1
        }
        onRejected: root.pendingDeleteRow = -1
    }

    ModernDialog {
        id: tsslDeleteDialog
        destructive: true
        title: t("m3u8s.deleteTitle")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 480)

        BodyText {
            width: parent.width
            text: t("m3u8s.deletePrompt")
            wrapMode: Text.WordWrap
        }

        onAccepted: {
            appViewModel.deleteManagedTssl(root.pendingTsslDeleteDigest)
            root.pendingTsslDeleteDigest = ""
        }
        onRejected: root.pendingTsslDeleteDigest = ""
    }

    ModernDialog {
        id: tsslBatchManageDialog
        title: t("m3u8s.batchManage")
        standardButtons: Dialog.Cancel
        width: Math.min(root.width - 64, 900)
        height: Math.min(root.height - 72, 620)

        Connections {
            target: appViewModel.tsslBatchPackages

            function onAvailableDatesChanged() {
                if (root.pendingTsslBatchDate.length === 0) {
                    return
                }
                if (!appViewModel.tsslBatchPackages.availableDates.includes(root.pendingTsslBatchDate)) {
                    root.pendingTsslBatchDate = ""
                    return
                }
                appViewModel.tsslBatchPackages.dateFilter = root.pendingTsslBatchDate
                root.pendingTsslBatchDate = ""
            }
        }

        onOpened: {
            root.clearTsslBatchSelection()
            // Batch management needs every package parsed, so the scan is started here
            // instead of on every manager refresh.
            appViewModel.refreshTsslBatchPackages()
            var dates = appViewModel.tsslPackages.availableDates
            root.selectedTsslBatchDate = dates.length > 0 ? String(dates[0]) : ""
            root.pendingTsslBatchDate = root.selectedTsslBatchDate
            appViewModel.tsslBatchPackages.dateFilter = root.selectedTsslBatchDate
        }

        RowLayout {
            width: parent.width
            height: parent.height
            spacing: 12

            Rectangle {
                Layout.preferredWidth: 188
                Layout.fillHeight: true
                radius: 9
                color: theme.bg
                border.color: theme.border

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: t("m3u8s.filterDate")
                        color: theme.text
                        font.pixelSize: 14
                        font.bold: true
                    }

                    ListView {
                        id: tsslBatchDateList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 5
                        model: appViewModel.tsslBatchPackages.availableDates
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollIndicator.vertical: ScrollIndicator {}
                        cacheBuffer: 300
                        reuseItems: true
                        pixelAligned: true

                        delegate: Rectangle {
                            required property string modelData
                            width: tsslBatchDateList.width
                            height: 38
                            radius: 7
                            color: String(modelData) === root.selectedTsslBatchDate
                                ? root.withAlpha(m3u8sFlick.accentColor, darkTheme ? 0.22 : 0.12)
                                : dateMouse.containsMouse ? theme.elevatedHover : "transparent"
                            border.color: String(modelData) === root.selectedTsslBatchDate
                                ? root.withAlpha(m3u8sFlick.accentColor, 0.58) : "transparent"

                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 8
                                text: modelData
                                color: String(modelData) === root.selectedTsslBatchDate
                                    ? m3u8sFlick.accentColor : theme.text
                                font.pixelSize: 13
                                font.bold: String(modelData) === root.selectedTsslBatchDate
                                verticalAlignment: Text.AlignVCenter
                            }

                            MouseArea {
                                id: dateMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    root.selectedTsslBatchDate = String(modelData)
                                    root.clearTsslBatchSelection()
                                    appViewModel.tsslBatchPackages.dateFilter = root.selectedTsslBatchDate
                                }
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true

                    Label {
                        Layout.fillWidth: true
                        text: root.selectedTsslBatchDate.length > 0
                            ? root.selectedTsslBatchDate : t("m3u8s.noDateResults")
                        color: theme.text
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        implicitWidth: tsslBatchSelectedCount.implicitWidth + 20
                        Layout.preferredHeight: 28
                        radius: 14
                        color: root.selectedTsslRows.length > 0
                            ? root.withAlpha(m3u8sFlick.accentColor, darkTheme ? 0.20 : 0.11)
                            : theme.input
                        border.color: root.selectedTsslRows.length > 0
                            ? root.withAlpha(m3u8sFlick.accentColor, 0.58) : theme.border

                        Label {
                            id: tsslBatchSelectedCount
                            anchors.centerIn: parent
                            text: t("m3u8s.batchSelectedCount").arg(root.selectedTsslRows.length)
                            color: root.selectedTsslRows.length > 0
                                ? m3u8sFlick.accentColor : theme.muted
                            font.pixelSize: 12
                            font.bold: root.selectedTsslRows.length > 0
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 9
                    color: theme.bg
                    border.color: theme.border
                    clip: true

                    ListView {
                        id: tsslBatchManageChoices
                        anchors.fill: parent
                        anchors.margins: 1
                        model: appViewModel.tsslBatchPackages
                        spacing: 1
                        cacheBuffer: 144
                        boundsBehavior: Flickable.StopAtBounds
                        clip: true
                        ScrollIndicator.vertical: ScrollIndicator {}
                        reuseItems: true
                        pixelAligned: true

                        delegate: CheckBox {
                                    id: tsslBatchManageChoice
                                    required property int index
                                    required property string rootDigest
                                    required property string identifierPreview
                                    required property real fileSize
                                    required property int segmentCount
                                    required property bool validPackage
                                    required property string validationError

                                    width: ListView.view.width
                                    height: 72
                                    leftPadding: 48
                                    rightPadding: 14
                                    topPadding: 9
                                    bottomPadding: 9
                                    checked: root.isTsslRowSelected(tsslBatchManageChoice.index)
                                    opacity: tsslBatchManageChoice.validPackage ? 1 : 0.7
                                    onClicked: root.setTsslRowSelected(tsslBatchManageChoice.index, checked)

                                    indicator: Rectangle {
                                        x: 15
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 20
                                        height: 20
                                        radius: 5
                                        color: tsslBatchManageChoice.checked
                                            ? m3u8sFlick.accentColor : theme.input
                                        border.color: tsslBatchManageChoice.checked
                                            ? m3u8sFlick.accentColor : theme.border

                                        Label {
                                            anchors.centerIn: parent
                                            visible: tsslBatchManageChoice.checked
                                            text: "\u2713"
                                            color: "#ffffff"
                                            font.pixelSize: 12
                                            font.bold: true
                                        }
                                    }

                                    contentItem: ColumnLayout {
                                        spacing: 3

                                        Label {
                                            Layout.fillWidth: true
                                            text: tsslBatchManageChoice.validPackage
                                                ? t("m3u8s.identifier") + "  " + tsslBatchManageChoice.identifierPreview
                                                : t("m3u8s.invalidSavedPackage")
                                            color: theme.text
                                            font.pixelSize: 13
                                            font.bold: true
                                            font.family: tsslBatchManageChoice.validPackage ? "monospace" : root.font.family
                                            elide: Text.ElideMiddle
                                        }

                                        MutedText {
                                            Layout.fillWidth: true
                                            text: tsslBatchManageChoice.validPackage
                                                ? "SHA-256  " + tsslBatchManageChoice.rootDigest
                                                : tsslBatchManageChoice.validationError
                                            color: tsslBatchManageChoice.validPackage ? theme.muted : theme.danger
                                            font.pixelSize: 11
                                            font.family: tsslBatchManageChoice.validPackage ? "monospace" : root.font.family
                                            elide: Text.ElideMiddle
                                        }

                                        MutedText {
                                            visible: tsslBatchManageChoice.validPackage
                                            text: t("m3u8s.segments").arg(tsslBatchManageChoice.segmentCount)
                                                + "  ·  " + root.formatBytes(tsslBatchManageChoice.fileSize)
                                            font.pixelSize: 11
                                        }
                                    }

                                    background: Rectangle {
                                        radius: 7
                                        color: tsslBatchManageChoice.checked
                                            ? root.withAlpha(m3u8sFlick.accentColor, darkTheme ? 0.16 : 0.08)
                                            : tsslBatchManageChoice.hovered ? theme.elevatedHover : theme.surface
                                        border.width: tsslBatchManageChoice.checked ? 1 : 0
                                        border.color: root.withAlpha(m3u8sFlick.accentColor, 0.62)

                                        Behavior on color {
                                            ColorAnimation { duration: 120; easing.type: Easing.OutCubic }
                                        }

                                        Rectangle {
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: 3
                                            radius: 2
                                            visible: tsslBatchManageChoice.checked
                                            color: m3u8sFlick.accentColor
                                            opacity: 0.92
                                        }
                                    }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    ModernButton {
                        text: t("m3u8s.batchSelectVisible")
                        enabled: appViewModel.tsslBatchPackages.count > 0
                        onClicked: root.setTsslRows(
                            appViewModel.tsslBatchPackages.allRows())
                    }

                    ModernButton {
                        text: t("m3u8s.batchExportClear")
                        enabled: root.selectedTsslRows.length > 0
                        onClicked: root.clearTsslBatchSelection()
                    }

                    Item { Layout.fillWidth: true }

                    ModernButton {
                        text: t("m3u8s.batchExportSelected")
                        enabled: root.selectedTsslRows.length > 0
                            && appViewModel.tsslBatchPackages.validCount > 0
                            && !appViewModel.m3u8sBatchExporting
                        onClicked: {
                            appViewModel.exportManagedTsslBatch(
                                root.copyTsslRows(root.selectedTsslRows))
                            tsslBatchManageDialog.close()
                        }
                    }

                    ModernButton {
                        text: t("m3u8s.batchDelete")
                        danger: true
                        enabled: root.selectedTsslRows.length > 0
                            && !appViewModel.m3u8sBatchExporting
                        onClicked: tsslBatchDeleteDialog.open()
                    }
                }
            }
        }
    }

    ModernDialog {
        id: tsslBatchDeleteDialog
        destructive: true
        title: t("m3u8s.batchDeleteTitle")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 520)

        BodyText {
            width: parent.width
            text: t("m3u8s.batchDeletePrompt").arg(root.selectedTsslRows.length)
            wrapMode: Text.WordWrap
        }

        onAccepted: {
            appViewModel.deleteManagedTsslBatch(root.copyTsslRows(root.selectedTsslRows))
            root.clearTsslBatchSelection()
            tsslBatchManageDialog.close()
        }
    }

    ModernDialog {
        id: tsslBatchExportDialog
        property var selectedRows: []

        function containsRow(row) {
            return selectedRows.indexOf(row) >= 0
        }

        function copyRows(rows) {
            var copied = []
            for (var index = 0; index < rows.length; ++index) {
                copied.push(Number(rows[index]))
            }
            return copied
        }

        function setRowSelected(row, selected) {
            var updated = copyRows(selectedRows)
            var position = updated.indexOf(row)
            if (selected && position < 0) {
                updated.push(row)
                updated.sort(function(left, right) { return left - right })
            } else if (!selected && position >= 0) {
                updated.splice(position, 1)
            }
            selectedRows = updated
        }

        function exportRows(rows) {
            var copied = copyRows(rows)
            if (copied.length === 0) {
                return
            }
            close()
            appViewModel.exportManagedTsslBatch(copied)
        }

        title: t("m3u8s.batchExportTitle")
        standardButtons: Dialog.Cancel
        width: Math.min(root.width - 64, 720)
        onOpened: {
            selectedRows = []
            appViewModel.tsslBatchPackages.dateFilter = ""
        }
        onClosed: selectedRows = []

        ColumnLayout {
            width: parent.width
            spacing: 12

            BodyText {
                Layout.fillWidth: true
                text: t("m3u8s.batchExportPrompt")
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: t("m3u8s.batchExportSelectedCount").arg(tsslBatchExportDialog.selectedRows.length)
                    color: theme.muted
                    font.pixelSize: 12
                    font.bold: true
                }

                ModernButton {
                    text: t("m3u8s.batchExportSelectAll")
                    enabled: appViewModel.tsslBatchPackages.validCount > 0
                    onClicked: tsslBatchExportDialog.selectedRows =
                        tsslBatchExportDialog.copyRows(appViewModel.tsslBatchPackages.validRows())
                }

                ModernButton {
                    text: t("m3u8s.batchExportClear")
                    enabled: tsslBatchExportDialog.selectedRows.length > 0
                    onClicked: tsslBatchExportDialog.selectedRows = []
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(tsslBatchExportChoices.implicitHeight + 2,
                                                 Math.max(190, root.height - 390))
                radius: 8
                color: theme.bg
                border.color: theme.border
                clip: true

                Flickable {
                    anchors.fill: parent
                    anchors.margins: 1
                    contentWidth: width
                    contentHeight: tsslBatchExportChoices.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    ScrollIndicator.vertical: ScrollIndicator {}

                    ColumnLayout {
                        id: tsslBatchExportChoices
                        width: parent.width
                        spacing: 1

                        Repeater {
                            model: appViewModel.tsslBatchPackages

                            delegate: CheckBox {
                                id: tsslBatchChoice
                                required property int index
                                required property string rootDigest
                                required property string identifierPreview
                                required property real fileSize
                                required property int segmentCount
                                required property bool validPackage
                                required property string validationError

                                Layout.fillWidth: true
                                Layout.preferredHeight: 72
                                leftPadding: 48
                                rightPadding: 14
                                topPadding: 9
                                bottomPadding: 9
                                enabled: tsslBatchChoice.validPackage
                                checked: tsslBatchExportDialog.containsRow(tsslBatchChoice.index)
                                opacity: enabled ? 1 : 0.62
                                Accessible.name: tsslBatchChoice.validPackage
                                    ? t("m3u8s.identifier") + " " + tsslBatchChoice.identifierPreview
                                    : t("m3u8s.invalidSavedPackage")
                                onClicked: tsslBatchExportDialog.setRowSelected(tsslBatchChoice.index, checked)

                                indicator: Rectangle {
                                    x: 15
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 20
                                    height: 20
                                    radius: 5
                                    color: tsslBatchChoice.checked
                                        ? root.serviceAccentColor("M3u8s") : theme.input
                                    border.color: tsslBatchChoice.checked
                                        ? root.serviceAccentColor("M3u8s") : theme.border

                                    Label {
                                        anchors.centerIn: parent
                                        visible: tsslBatchChoice.checked
                                        text: "✓"
                                        color: "#ffffff"
                                        font.pixelSize: 12
                                        font.bold: true
                                    }
                                }

                                contentItem: ColumnLayout {
                                    spacing: 3

                                    Label {
                                        Layout.fillWidth: true
                                        text: tsslBatchChoice.validPackage
                                            ? t("m3u8s.identifier") + "  " + tsslBatchChoice.identifierPreview
                                            : t("m3u8s.invalidSavedPackage")
                                        color: theme.text
                                        font.pixelSize: 13
                                        font.bold: true
                                        font.family: tsslBatchChoice.validPackage ? "monospace" : root.font.family
                                        elide: Text.ElideMiddle
                                    }

                                    MutedText {
                                        Layout.fillWidth: true
                                        text: tsslBatchChoice.validPackage
                                            ? "SHA-256  " + tsslBatchChoice.rootDigest
                                            : tsslBatchChoice.validationError
                                        color: tsslBatchChoice.validPackage ? theme.muted : theme.danger
                                        font.pixelSize: 11
                                        font.family: tsslBatchChoice.validPackage ? "monospace" : root.font.family
                                        elide: Text.ElideMiddle
                                    }

                                    MutedText {
                                        visible: tsslBatchChoice.validPackage
                                        text: t("m3u8s.segments").arg(tsslBatchChoice.segmentCount)
                                            + "  ·  " + root.formatBytes(tsslBatchChoice.fileSize)
                                        font.pixelSize: 11
                                    }
                                }

                                background: Rectangle {
                                    color: tsslBatchChoice.checked
                                        ? root.withAlpha(root.serviceAccentColor("M3u8s"), darkTheme ? 0.16 : 0.08)
                                        : tsslBatchChoice.hovered && tsslBatchChoice.enabled
                                            ? theme.elevatedHover : theme.surface
                                    border.width: tsslBatchChoice.checked ? 1 : 0
                                    border.color: root.withAlpha(root.serviceAccentColor("M3u8s"), 0.62)
                                }
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Item { Layout.fillWidth: true }

                ModernButton {
                    text: t("m3u8s.batchExportAll")
                    enabled: appViewModel.tsslBatchPackages.validCount > 0
                    onClicked: tsslBatchExportDialog.exportRows(appViewModel.tsslBatchPackages.validRows())
                }

                ModernButton {
                    text: t("m3u8s.batchExportSelected")
                    enabled: tsslBatchExportDialog.selectedRows.length > 0
                    onClicked: tsslBatchExportDialog.exportRows(tsslBatchExportDialog.selectedRows)
                }
            }
        }
    }

    ModernDialog {
        id: globalHistoryManagementDialog
        title: t("globalHistory.managementTitle")
        standardButtons: Dialog.Cancel
        width: Math.min(root.width - 64, 900)
        height: Math.min(root.height - 72, 620)

        onOpened: appViewModel.openGlobalHistoryManagement()

        RowLayout {
            width: parent.width
            height: parent.height
            spacing: 12

            Rectangle {
                Layout.preferredWidth: 188
                Layout.fillHeight: true
                radius: 9
                color: theme.bg
                border.color: theme.border

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: t("globalHistory.managementDate")
                        color: theme.text
                        font.pixelSize: 14
                        font.bold: true
                    }

                    ListView {
                        id: globalHistoryManagementDates
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 5
                        model: appViewModel.globalHistoryDates
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollIndicator.vertical: ScrollIndicator {}
                        cacheBuffer: 300
                        reuseItems: true
                        pixelAligned: true

                        delegate: Rectangle {
                            required property string modelData
                            width: globalHistoryManagementDates.width
                            height: 38
                            radius: 7
                            color: modelData === appViewModel.globalHistoryManagementDate
                                ? root.withAlpha(root.serviceAccentColor("History"), darkTheme ? 0.22 : 0.12)
                                : globalHistoryManagementDateMouse.containsMouse ? theme.elevatedHover : "transparent"
                            border.color: modelData === appViewModel.globalHistoryManagementDate
                                ? root.withAlpha(root.serviceAccentColor("History"), 0.58) : "transparent"

                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 8
                                text: modelData
                                color: modelData === appViewModel.globalHistoryManagementDate
                                    ? root.serviceAccentColor("History") : theme.text
                                font.pixelSize: 13
                                font.bold: modelData === appViewModel.globalHistoryManagementDate
                                verticalAlignment: Text.AlignVCenter
                            }

                            MouseArea {
                                id: globalHistoryManagementDateMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: appViewModel.selectGlobalHistoryManagementDate(String(modelData))
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true

                    Label {
                        Layout.fillWidth: true
                        text: appViewModel.globalHistoryManagementDate.length > 0
                            ? appViewModel.globalHistoryManagementDate
                            : t("globalHistory.managementEmpty")
                        color: theme.text
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    LoadingSpinner {
                        visible: appViewModel.globalHistoryManagementLoading
                        running: visible
                        implicitWidth: 22
                        implicitHeight: 22
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 9
                    color: theme.bg
                    border.color: theme.border
                    clip: true

                    ListView {
                        id: globalHistoryManagementList
                        anchors.fill: parent
                        anchors.margins: 1
                        model: appViewModel.globalHistoryDayItems
                        spacing: 1
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollIndicator.vertical: ScrollIndicator {}
                        cacheBuffer: 400
                        reuseItems: true
                        pixelAligned: true

                        delegate: Rectangle {
                            id: globalHistoryManagementRow
                            required property string sourceType
                            required property string serviceName
                            required property string title
                            required property string subtitle
                            required property string playedTime
                            required property bool completed
                            required property bool privacyMode
                            readonly property color accentColor: root.serviceAccentColor(sourceType)

                            width: globalHistoryManagementList.width
                            height: 76
                            color: theme.surface

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 13
                                anchors.rightMargin: 13
                                spacing: 11

                                ServiceTypeIcon {
                                    Layout.preferredWidth: 38
                                    Layout.preferredHeight: 38
                                    serviceType: globalHistoryManagementRow.sourceType
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Label {
                                        Layout.fillWidth: true
                                        text: globalHistoryManagementRow.title
                                        color: theme.text
                                        font.pixelSize: 14
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }

                                    MutedText {
                                        Layout.fillWidth: true
                                        text: globalHistoryManagementRow.subtitle.length > 0
                                            && globalHistoryManagementRow.serviceName.length > 0
                                            ? globalHistoryManagementRow.subtitle + " · "
                                                + globalHistoryManagementRow.serviceName
                                            : globalHistoryManagementRow.subtitle.length > 0
                                                ? globalHistoryManagementRow.subtitle
                                                : globalHistoryManagementRow.serviceName
                                        elide: Text.ElideRight
                                    }
                                }

                                Label {
                                    visible: globalHistoryManagementRow.privacyMode
                                    text: t("globalHistory.privateBadge")
                                    color: theme.primary
                                    font.pixelSize: 10
                                    font.bold: true
                                }

                                Label {
                                    text: globalHistoryManagementRow.completed
                                        ? t("globalHistory.completed")
                                        : t("globalHistory.started")
                                    color: globalHistoryManagementRow.completed ? theme.success : theme.muted
                                    font.pixelSize: 11
                                }

                                MutedText {
                                    Layout.preferredWidth: 44
                                    text: globalHistoryManagementRow.playedTime
                                    font.pixelSize: 11
                                    horizontalAlignment: Text.AlignRight
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 8
                        visible: appViewModel.globalHistoryDayItems.count === 0

                        ServiceTypeIcon {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: 42
                            Layout.preferredHeight: 42
                            serviceType: "History"
                        }

                        MutedText {
                            Layout.alignment: Qt.AlignHCenter
                            text: t("globalHistory.managementEmpty")
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true

                    Item { Layout.fillWidth: true }

                    ModernButton {
                        text: t("globalHistory.managementDelete")
                        danger: true
                        enabled: appViewModel.globalHistoryManagementDate.length > 0
                            && appViewModel.globalHistoryDayItems.count > 0
                            && !appViewModel.globalHistoryManagementLoading
                        onClicked: globalHistoryManagementDeleteDialog.open()
                    }
                }
            }
        }
    }

    ModernDialog {
        id: globalHistoryManagementDeleteDialog
        destructive: true
        title: t("globalHistory.managementDeleteTitle")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 540)

        BodyText {
            width: parent.width
            text: t("globalHistory.managementDeletePrompt")
                .arg(appViewModel.globalHistoryManagementDate)
            wrapMode: Text.WordWrap
        }

        onAccepted: appViewModel.deleteGlobalHistoryManagementDate()
    }

    ModernDialog {
        id: scheduledTaskEditorDialog
        property bool editing: false
        title: editing ? t("schedule.edit") : t("schedule.add")
        standardButtons: Dialog.Cancel
        width: Math.min(root.width - 64, 680)

        Flickable {
            id: scheduledTaskEditorFlick
            width: parent.width
            implicitHeight: Math.min(editorColumn.implicitHeight, Math.max(300, root.height - 230))
            contentWidth: width
            contentHeight: editorColumn.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            ColumnLayout {
                id: editorColumn
                width: scheduledTaskEditorFlick.width - 14
                spacing: 12

            SettingRow {
                label: t("schedule.source")
                ModernComboBox {
                    Layout.preferredWidth: 360
                    model: appViewModel.scheduledEmbySources
                    textRole: "name"
                    currentIndex: appViewModel.scheduledTaskSourceIndex
                    enabled: count > 0
                    onActivated: appViewModel.scheduledTaskSourceIndex = index
                }
            }

            SettingRow {
                label: t("schedule.type")
                ModernComboBox {
                    Layout.preferredWidth: 360
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: t("schedule.typeManual"), value: "manual" },
                        { label: t("schedule.typeDaily"), value: "daily" },
                        { label: t("schedule.typeWeekly"), value: "weekly" },
                        { label: t("schedule.typeMonthly"), value: "monthly" },
                        { label: t("schedule.typeCustomMonthly"), value: "custom_monthly" }
                    ]
                    currentIndex: appViewModel.scheduledTaskScheduleType === "manual" ? 0
                        : appViewModel.scheduledTaskScheduleType === "daily" ? 1
                        : appViewModel.scheduledTaskScheduleType === "weekly" ? 2
                        : appViewModel.scheduledTaskScheduleType === "monthly" ? 3 : 4
                    onActivated: appViewModel.scheduledTaskScheduleType = model[index].value
                }
            }

            SettingRow {
                visible: appViewModel.scheduledTaskScheduleType !== "manual"
                label: t("schedule.startTime")
                RowLayout {
                    Layout.fillWidth: false
                    Layout.preferredWidth: 360
                    spacing: 8

                    ModernSpinBox {
                        from: 0
                        to: 23
                        value: appViewModel.scheduledTaskStartHour
                        editable: true
                        textFromValue: function(value, locale) {
                            return value < 10 ? "0" + value : value.toString()
                        }
                        onValueModified: appViewModel.scheduledTaskStartHour = value
                    }

                    Label {
                        text: ":"
                        color: theme.text
                        font.pixelSize: 17
                        font.bold: true
                    }

                    ModernSpinBox {
                        from: 0
                        to: 59
                        stepSize: 5
                        value: appViewModel.scheduledTaskStartMinute
                        editable: true
                        textFromValue: function(value, locale) {
                            return value < 10 ? "0" + value : value.toString()
                        }
                        onValueModified: appViewModel.scheduledTaskStartMinute = value
                    }
                    Item { Layout.fillWidth: true }
                }
            }

            SettingRow {
                visible: appViewModel.scheduledTaskScheduleType === "weekly"
                label: t("schedule.weekday")
                ModernComboBox {
                    Layout.preferredWidth: 360
                    model: [
                        t("schedule.weekday1"), t("schedule.weekday2"), t("schedule.weekday3"),
                        t("schedule.weekday4"), t("schedule.weekday5"), t("schedule.weekday6"),
                        t("schedule.weekday7")
                    ]
                    currentIndex: appViewModel.scheduledTaskWeekday - 1
                    onActivated: appViewModel.scheduledTaskWeekday = index + 1
                }
            }

            SettingRow {
                visible: appViewModel.scheduledTaskScheduleType === "monthly"
                label: t("schedule.monthDay")
                RowLayout {
                    Layout.fillWidth: false
                    Layout.preferredWidth: 360
                    ModernSpinBox {
                        from: 1
                        to: 31
                        value: appViewModel.scheduledTaskMonthDay
                        editable: true
                        onValueModified: appViewModel.scheduledTaskMonthDay = value
                    }
                    Item { Layout.fillWidth: true }
                }
            }

            SettingRow {
                visible: appViewModel.scheduledTaskScheduleType === "custom_monthly"
                label: t("schedule.customDays")

                GridLayout {
                    Layout.fillWidth: false
                    Layout.preferredWidth: 360
                    columns: 7
                    columnSpacing: 7
                    rowSpacing: 7

                    Repeater {
                        model: 31

                        delegate: ModernButton {
                            accent: appViewModel.scheduledTaskCustomMonthDays.indexOf(index + 1) >= 0
                            Layout.preferredWidth: 42
                            Layout.preferredHeight: 34
                            leftPadding: 0
                            rightPadding: 0
                            text: (index + 1).toString()
                            onClicked: appViewModel.toggleScheduledTaskCustomMonthDay(index + 1)
                        }
                    }
                }
            }

            SettingRow {
                label: t("schedule.duration")
                RowLayout {
                    Layout.fillWidth: false
                    Layout.preferredWidth: 360
                    spacing: 10
                    ModernSpinBox {
                        from: 5
                        to: 720
                        stepSize: 5
                        value: appViewModel.scheduledTaskDurationMinutes
                        onValueModified: appViewModel.scheduledTaskDurationMinutes = value
                    }
                    MutedText { text: t("schedule.minutes") }
                    Item { Layout.fillWidth: true }
                }
            }

            SettingRow {
                visible: appViewModel.scheduledTaskScheduleType !== "manual"
                label: t("schedule.enabled")
                RowLayout {
                    Layout.fillWidth: false
                    Layout.preferredWidth: 360
                    ModernSwitch {
                        Accessible.name: t("schedule.enabled")
                        checked: appViewModel.scheduledTaskEnabled
                        onToggled: appViewModel.scheduledTaskEnabled = checked
                    }
                    Item { Layout.fillWidth: true }
                }
            }

            MutedText {
                Layout.fillWidth: true
                visible: appViewModel.scheduledEmbySources.count === 0
                text: t("schedule.noSources")
                color: theme.mediaFocus
                wrapMode: Text.WordWrap
            }

            MutedText {
                Layout.fillWidth: true
                visible: appViewModel.scheduledEmbySources.count > 0
                text: appViewModel.scheduledTaskScheduleType === "manual"
                    ? t("schedule.manualHint") : t("schedule.scheduledHint")
                wrapMode: Text.WordWrap
            }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    ModernButton {
                        text: t("schedule.save")
                        accent: true
                        enabled: appViewModel.scheduledEmbySources.count > 0
                        onClicked: {
                            if (appViewModel.saveScheduledPlaybackTask()) {
                                scheduledTaskEditorDialog.close()
                            }
                        }
                    }
                    ModernButton {
                        text: t("schedule.saveAndRun")
                        enabled: appViewModel.scheduledEmbySources.count > 0
                            && !appViewModel.scheduledPlaybackActive
                            && !appViewModel.scheduledPlaybackWaiting
                        onClicked: {
                            if (appViewModel.saveAndRunScheduledPlaybackTask()) {
                                scheduledTaskEditorDialog.close()
                            }
                        }
                    }
                }
            }
        }
    }

    ModernDialog {
        id: scheduledTaskDeleteDialog
        destructive: true
        title: t("schedule.deleteTitle")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(root.width - 64, 440)

        BodyText {
            width: parent.width
            text: t("schedule.deletePrompt")
            wrapMode: Text.WordWrap
        }

        onAccepted: {
            appViewModel.deleteScheduledPlaybackTask(root.pendingScheduledDeleteRow)
            root.pendingScheduledDeleteRow = -1
        }
        onRejected: root.pendingScheduledDeleteRow = -1
    }

    component MacTitleBarDragArea: MouseArea {
        enabled: root.usesMacUnifiedTitleBar && root.visibility !== Window.FullScreen
        acceptedButtons: Qt.LeftButton
        property point pressPosition
        property bool systemMoving: false
        onPressed: mouse => {
            pressPosition = Qt.point(mouse.x, mouse.y)
            systemMoving = windowAppearanceController.startSystemMove()
        }
        onPositionChanged: mouse => {
            if (pressed && !systemMoving) {
                windowAppearanceController.moveWindowBy(Qt.point(mouse.x - pressPosition.x,
                                                                mouse.y - pressPosition.y))
            }
        }
        onDoubleClicked: windowAppearanceController.performTitleBarDoubleClick()
    }

    Item {
        id: windowHeader
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        z: 9000
        readonly property bool applicationToolbarVisible: !root.playerImmersive
            && audioMotion.view !== "player"
            && appViewModel.currentView !== "details"
            && !root.immersiveMediaHome
        readonly property int toolbarHeight: root.usesMacUnifiedTitleBar
            ? Math.min(56, Math.max(52, windowAppearanceController.unifiedTitleBarHeight)) : 64
        height: applicationToolbarVisible ? toolbarHeight : 0

        // The three header groups (page actions, section chip, caption buttons) share one capsule
        // treatment so they read as a family now that the header itself is flush with the page.
        readonly property real plateRadius: 14
        readonly property real platePadding: 4
        // Composite over the blended header: dark -> (27,32,40) fill with a (43,51,62) edge, light ->
        // near-white fill with a (222,229,237) edge. Both stay one step above theme.bg, never below.
        readonly property color plateFill: root.withAlpha(theme.elevated, darkTheme ? 0.85 : 0.96)
        readonly property color plateBorder: root.withAlpha(theme.border, darkTheme ? 0.85 : 0.80)


        ToolBar {
            id: applicationToolbar
            y: 0
            width: parent.width
            height: windowHeader.height
            padding: 0
            topPadding: 0
            bottomPadding: 0
            leftPadding: 0
            rightPadding: 0
            visible: windowHeader.applicationToolbarVisible
            enabled: visible
            // Same color as the page below (`theme.bg`, which is also the window color) and no
            // bottom hairline: the header used to be theme.surface, which cut a visible band across
            // the top of the services page.
            background: Rectangle {
                color: theme.bg
                border.width: 0
            }

            MacTitleBarDragArea {
                anchors.fill: parent
            }

            DragHandler {
                parent: applicationToolbar
                target: null
                acceptedButtons: Qt.LeftButton
                enabled: root.usesCustomTitleBar
                onActiveChanged: {
                    if (active && root.visibility !== Window.FullScreen) {
                        windowAppearanceController.startSystemMove()
                    }
                }
            }

            RowLayout {
                readonly property real leftInset: root.macTrafficLightsInset > 0
                    ? Math.max(108, root.macTrafficLightsInset) : 16
                x: leftInset
                y: 0
                width: applicationToolbar.width - leftInset
                    - (root.usesCustomTitleBar ? 140 : 16)
                height: applicationToolbar.height
                spacing: 8

            IconButton {
                id: headerBackButton
                text: "\u2190"
                visible: appViewModel.currentView !== "services"
                implicitWidth: 42
                implicitHeight: 40
                font.pixelSize: 20
                scale: down ? 0.95 : 1
                Accessible.name: t("action.back")
                ToolTip.visible: hovered
                ToolTip.text: t("action.back")

                onClicked: {
                    if (appViewModel.currentView === "settings") {
                        appViewModel.backToServices()
                    } else if (appViewModel.currentView === "history" || appViewModel.currentView === "globalHistory"
                            || appViewModel.currentView === "m3u8sManager"
                            || appViewModel.currentView === "encryptedHlsRestore") {
                        appViewModel.backToServices()
                    } else if (appViewModel.currentView === "scheduledTasks") {
                        appViewModel.backToServices()
                    } else if (appViewModel.currentView === "player" && appViewModel.webDavAudioPlaybackActive) {
                        appViewModel.minimizeWebDavAudioPlayer()
                    } else if (appViewModel.currentView === "webdav") {
                        appViewModel.webDavBack()
                    } else if (appViewModel.currentView === "local") {
                        appViewModel.localMediaBack()
                    } else if (appViewModel.currentView === "link") {
                        appViewModel.backToServices()
                    } else if (appViewModel.currentView === "search") {
                        appViewModel.clearServerSearch()
                    } else if (appViewModel.currentView === "library") {
                        appViewModel.mediaLibraryBack()
                    } else if (appViewModel.currentView === "details") {
                        appViewModel.mediaDetailsBack()
                    } else if (appViewModel.currentView === "home") {
                        appViewModel.backToServices()
                    } else {
                        appViewModel.backToHome()
                    }
                }
            }

            ColumnLayout {
                spacing: 0
                Layout.fillWidth: appViewModel.currentView !== "services"
                    && !root.useTraditionalMediaHome
                Layout.minimumWidth: appViewModel.currentView === "services" ? 150 : 0
                Layout.preferredWidth: appViewModel.currentView === "services" ? 150
                    : root.useTraditionalMediaHome ? 230 : -1
                Layout.maximumWidth: appViewModel.currentView === "services" ? 150
                    : root.useTraditionalMediaHome ? 230 : 16777215

                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    enabled: root.usesCustomTitleBar
                    exclusiveSignals: TapHandler.DoubleTap
                    onDoubleTapped: {
                        windowAppearanceController.performTitleBarDoubleClick()
                    }
                }

                RowLayout {
                    id: pageTitleRow
                    Layout.fillWidth: true
                    spacing: 8
                    property real privacyBadgeWidth: 76

                    Label {
                        // Let the row reserve space for the badge before eliding the title.
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.maximumWidth: Math.ceil(implicitWidth) + 2
                        text: appViewModel.currentView === "settings" ? t("settings.title")
                            : appViewModel.currentView === "history" ? t("history.title")
                            : appViewModel.currentView === "globalHistory" ? t("globalHistory.title")
                            : appViewModel.currentView === "m3u8sManager" ? t("m3u8s.title")
                            : appViewModel.currentView === "encryptedHlsRestore" ? t("restore.title")
                            : appViewModel.currentView === "scheduledTasks" ? t("nav.scheduledTasks")
                            : appViewModel.currentView === "local" ? t("local.title")
                            : appViewModel.currentView === "link" ? t("link.title")
                            : appViewModel.currentView === "services" ? t("nav.services")
                            : appViewModel.currentView === "library" ? appViewModel.currentLibraryName
                                : appViewModel.currentServerName
                        color: theme.text
                        font.pixelSize: 20
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        id: privacyModeBadge
                        visible: appViewModel.currentView === "services" && appViewModel.privacyMode
                        Layout.preferredHeight: 24
                        Layout.preferredWidth: pageTitleRow.privacyBadgeWidth
                        Layout.minimumWidth: pageTitleRow.privacyBadgeWidth
                        radius: 8
                        color: theme.primary
                        border.color: theme.primary

                        Label {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            text: t("history.privateBadge")
                            color: "#ffffff"
                            font.pixelSize: 11
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }

                    Item { Layout.fillWidth: true }
                }

                MutedText {
                    Layout.fillWidth: true
                    visible: !root.usesMacUnifiedTitleBar || appViewModel.currentView !== "services"
                    text: appViewModel.currentView === "settings" ? t("settings.subtitle")
                        : appViewModel.currentView === "history" ? (appViewModel.privacyMode ? t("history.subtitlePrivacy") : t("history.subtitle"))
                        : appViewModel.currentView === "globalHistory" ? t("globalHistory.subtitle")
                        : appViewModel.currentView === "m3u8sManager" ? t("m3u8s.subtitle")
                        : appViewModel.currentView === "encryptedHlsRestore" ? t("restore.subtitle")
                        : appViewModel.currentView === "scheduledTasks" ? t("schedule.subtitle")
                        : appViewModel.currentView === "local" ? (appViewModel.localMediaDirectoryOpen ? appViewModel.localMediaCurrentPath : t("local.subtitle"))
                        : appViewModel.currentView === "link" ? t("link.subtitle")
                        : appViewModel.currentView === "iptv" ? appViewModel.currentUser
                        : audioMotion.view === "navidrome" ? "Navidrome  ·  " + appViewModel.currentUser
                        : appViewModel.loggedIn ? appViewModel.currentUser
                        : t("nav.chooseSource")
                    elide: Text.ElideRight
                }
            }

            LoadingSpinner {
                running: (appViewModel.loading && appViewModel.loadingServiceCardId.length === 0)
                    || appViewModel.localMediaLoading
                visible: running
                implicitWidth: 28
                implicitHeight: 28
            }

            ToolbarGlyphButton {
                visible: root.useTraditionalMediaHome
                enabled: !appViewModel.loading
                tooltipVisible: true
                glyphSource: "qrc:/app/icons/glyphs/refresh.svg"
                description: t("action.refresh")
                onClicked: appViewModel.refreshHome()
            }

            ToolbarGlyphButton {
                visible: root.useTraditionalMediaHome
                enabled: !appViewModel.loading
                tooltipVisible: true
                glyphSource: "qrc:/app/icons/glyphs/sliders.svg"
                description: t("nav.settings")
                onClicked: appViewModel.openSettings()
            }

            MediaServerSearchBar {
                visible: appViewModel.serverSearchAvailable
                    && (appViewModel.currentView === "home" || appViewModel.currentView === "search")
                Layout.minimumWidth: visible ? (root.useTraditionalMediaHome ? 280 : 300) : 0
                Layout.preferredWidth: visible ? (root.useTraditionalMediaHome
                    ? 320 : Math.min(380, Math.max(320, root.width * 0.30))) : 0
                Layout.maximumWidth: visible ? Layout.preferredWidth : 0
            }


            ModernButton {
                text: t("action.refresh")
                visible: appViewModel.currentView === "home" && !root.useTraditionalMediaHome
                enabled: !appViewModel.loading
                onClicked: appViewModel.refreshHome()
            }

        }

        // Centered on the full toolbar rather than on the text row: that row reserves 140px on the
        // right for the caption buttons, and centering inside it would leave the group visibly left of
        // the window. The caption buttons keep their own fixed slot, and the group is hidden with the
        // toolbar itself because it is a child of it.
        Rectangle {
            id: serviceActionGroup
            visible: appViewModel.currentView === "services"
            enabled: !appViewModel.loading
            // The ToolBar reparents children into its contentItem, so anchoring to `applicationToolbar`
            // was rejected at runtime (grandparent) and the group collapsed onto the page title at
            // (6,0). The contentItem spans the toolbar, so centering on it is centering on the window.
            anchors.centerIn: parent
            width: serviceActionRow.implicitWidth + windowHeader.platePadding * 2
            height: serviceActionRow.implicitHeight + windowHeader.platePadding * 2
            radius: root.usesMacUnifiedTitleBar ? height / 2 : windowHeader.plateRadius
            color: windowHeader.plateFill
            border.width: 1
            border.color: windowHeader.plateBorder
            RowLayout {
                id: serviceActionRow
                anchors.centerIn: parent
                spacing: 4

                ToolbarGlyphButton {
                    glyphSource: appViewModel.privacyMode
                        ? "qrc:/app/icons/glyphs/lock-open.svg"
                        : "qrc:/app/icons/glyphs/lock.svg"
                    description: t("nav.privacy")
                    selected: appViewModel.privacyMode
                    onClicked: {
                        if (appViewModel.privacyMode) {
                            appViewModel.exitPrivacyMode()
                        } else if (appViewModel.privacyPinConfigured) {
                            privacyPinDialog.open()
                        } else {
                            appViewModel.unlockPrivacyMode("")
                            appViewModel.openSettings()
                        }
                    }
                }

                ToolbarGlyphButton {
                    visible: appViewModel.privacyMode
                    glyphSource: "qrc:/app/icons/glyphs/shield-dots.svg"
                    description: t("privacy.editCards")
                    onClicked: {
                        appViewModel.refreshPrivacyCards()
                        privacyCardsDialog.open()
                    }
                }

                ToolbarGlyphButton {
                    id: serviceMoreButton
                    glyphSource: "qrc:/app/icons/glyphs/ellipsis.svg"
                    description: t("action.more")
                    selected: serviceMorePopup.visible
                    onClicked: serviceMorePopup.visible
                        ? serviceMorePopup.close() : serviceMorePopup.open()

                    Popup {
                        id: serviceMorePopup
                        parent: Overlay.overlay
                        property point anchorPosition: Qt.point(0, 0)
                        x: Math.round(anchorPosition.x - width + 4)
                        y: Math.round(anchorPosition.y + 10)
                        width: 226
                        padding: 6
                        focus: true
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                        transformOrigin: Item.TopLeft

                        // The open animation runs in two phases: first the
                        // whole card drops down from the anchor (height
                        // unfolds), then it widens out to both sides. The
                        // transform origin sits on the button's center line
                        // near the popup's right edge, so the menu appears to
                        // unfold from the button itself. Background and
                        // content live in one clipped container so the card
                        // never paints outside its own bounds mid-animation.
                        property real revealScaleX: 1
                        property real revealScaleY: 1

                        onAboutToShow: {
                            anchorPosition = serviceMoreButton.mapToItem(
                                Overlay.overlay,
                                serviceMoreButton.width,
                                serviceMoreButton.height)
                            // Collapse to the animation's start state before the
                            // popup turns visible. These properties rest at 1, and
                            // on the first open the overlay and card are created
                            // lazily inside open(), so one frame could be painted
                            // at full size before the enter transition takes hold:
                            // a flash, then the reveal restarted. yScale 0 makes
                            // that first frame zero-height, so nothing can leak.
                            revealScaleX = 0.08
                            revealScaleY = 0
                        }

                        enter: Transition {
                            SequentialAnimation {
                                // Phase 1: drop down slowly - the menu unfolds
                                // downward as a narrow strip under the button,
                                // like a macOS panel sliding open.
                                ParallelAnimation {
                                    NumberAnimation {
                                        target: serviceMorePopup
                                        property: "opacity"
                                        from: 0
                                        to: 1
                                        duration: 160
                                        easing.type: Easing.OutCubic
                                    }
                                    NumberAnimation {
                                        target: serviceMorePopup
                                        property: "revealScaleY"
                                        from: 0
                                        to: 1
                                        duration: 220
                                        easing.type: Easing.OutQuart
                                    }
                                }
                                // Phase 2: widen out to both sides from the
                                // button's center line, with a smooth,
                                // no-bounce ease.
                                NumberAnimation {
                                    target: serviceMorePopup
                                    property: "revealScaleX"
                                    from: 0.08
                                    to: 1
                                    duration: 240
                                    easing.type: Easing.OutQuint
                                }
                            }
                        }

                        exit: Transition {
                            // Mirror of the open: fold back into the button.
                            SequentialAnimation {
                                NumberAnimation {
                                    target: serviceMorePopup
                                    property: "revealScaleX"
                                    to: 0.08
                                    duration: 140
                                    easing.type: Easing.InCubic
                                }
                                ParallelAnimation {
                                    NumberAnimation {
                                        target: serviceMorePopup
                                        property: "opacity"
                                        to: 0
                                        duration: 130
                                        easing.type: Easing.InCubic
                                    }
                                    NumberAnimation {
                                        target: serviceMorePopup
                                        property: "revealScaleY"
                                        to: 0
                                        duration: 150
                                        easing.type: Easing.InCubic
                                    }
                                }
                            }
                        }

                        // The card doubles as background and content host: the
                        // template does not automatically parent contentItem
                        // into background, so we embed the menu column here
                        // and leave contentItem empty. Scaling this single
                        // clipped item unfolds background and menu together.
                        background: Rectangle {
                            id: serviceMoreCard
                            radius: 8
                            color: theme.surface
                            border.width: 1
                            border.color: theme.border
                            clip: true

                            transform: [
                                Scale {
                                    xScale: serviceMorePopup.revealScaleX
                                    yScale: serviceMorePopup.revealScaleY
                                    // Widen around the button's center line,
                                    // which sits near the card's right edge.
                                    origin.x: serviceMorePopup.width - serviceMoreButton.width / 2
                                    origin.y: 0
                                }
                            ]

                            ColumnLayout {
                                id: serviceMoreColumn
                                anchors.fill: parent
                                anchors.margins: serviceMorePopup.padding
                                spacing: 2

                                ServiceToolMenuItem {
                                    Layout.fillWidth: true
                                    glyphSource: "qrc:/app/icons/glyphs/clock.svg"
                                    text: t("nav.scheduledTasks")
                                    onClicked: {
                                        serviceMorePopup.close()
                                        appViewModel.openScheduledPlaybackTasks()
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 8
                                    Layout.rightMargin: 8
                                    Layout.preferredHeight: 1
                                    color: theme.border
                                }

                                ServiceToolMenuItem {
                                    Layout.fillWidth: true
                                    glyphSource: "qrc:/app/icons/glyphs/chart.svg"
                                    text: t("nav.history")
                                    onClicked: {
                                        serviceMorePopup.close()
                                        appViewModel.openHistoryStats()
                                    }
                                }
                            }
                        }

                        // Height follows the menu column; implicitWidth keeps
                        // the explicit 226px popup width.
                        implicitHeight: serviceMoreColumn.implicitHeight + padding * 2

                        contentItem: Item {
                            implicitWidth: 10
                            implicitHeight: 10
                        }
                    }
                }

                ToolbarGlyphButton {
                    objectName: "addServiceButton"
                    glyphSource: "qrc:/app/icons/glyphs/plus.svg"
                    description: t("action.add")
                    onClicked: {
                        appViewModel.editingServices = false
                        appViewModel.beginAddServiceCard()
                        serviceDialog.open()
                    }
                }

                ToolbarGlyphButton {
                    glyphSource: appViewModel.editingServices
                        ? "qrc:/app/icons/glyphs/check.svg"
                        : "qrc:/app/icons/glyphs/pencil.svg"
                    description: appViewModel.editingServices ? t("action.done") : t("action.edit")
                    selected: appViewModel.editingServices
                    onClicked: appViewModel.editingServices = !appViewModel.editingServices
                }

                ToolbarGlyphButton {
                    glyphSource: "qrc:/app/icons/glyphs/sliders.svg"
                    description: t("nav.settings")
                    onClicked: appViewModel.openSettings()
                }
            }
        }

    }

    ModernDialog {
        id: m3u8sSourceDialog
        title: t("m3u8s.sourceDialogTitle")
        parent: Overlay.overlay
        x: Math.max(0, Math.round((parent.width - width) / 2))
        y: Math.max(0, Math.round((parent.height - height) / 2))
        width: Math.min(root.width - 64, 640)
        height: Math.min(root.height - 48, 400)

        ColumnLayout {
            id: m3u8sSourceColumn
            width: parent.width
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                ModernButton {
                    text: t("m3u8s.addVideos")
                    onClicked: appViewModel.chooseM3u8sVideoSources()
                }

                ModernButton {
                    text: t("m3u8s.addFolder")
                    onClicked: appViewModel.chooseM3u8sFolderSources()
                }

                Item { Layout.fillWidth: true }

                MutedText {
                    visible: appViewModel.m3u8sSelectedSources.length > 0
                    text: t("m3u8s.selectedSourceCount").arg(appViewModel.m3u8sSelectedSources.length)
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.minimumHeight: 88
                Layout.preferredHeight: Math.min(180,
                    Math.max(88, appViewModel.m3u8sSelectedSources.length * 48 + 12))
                radius: 8
                color: theme.input
                border.color: theme.border

                MutedText {
                    anchors.centerIn: parent
                    width: parent.width - 32
                    visible: appViewModel.m3u8sSelectedSources.length === 0
                    text: t("m3u8s.noSelectedSources")
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }

                ListView {
                    anchors.fill: parent
                    anchors.margins: 6
                    visible: appViewModel.m3u8sSelectedSources.length > 0
                    clip: true
                    spacing: 4
                    model: appViewModel.m3u8sSelectedSources
                    cacheBuffer: 220
                    reuseItems: true
                    pixelAligned: true
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        required property string modelData
                        required property int index
                        width: ListView.view.width
                        height: 44
                        radius: 7
                        color: theme.surface
                        border.color: theme.border

                        Label {
                            anchors.left: parent.left
                            anchors.right: removeSourceButton.left
                            anchors.leftMargin: 12
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: parent.modelData
                            color: theme.text
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                        }

                        ToolbarGlyphButton {
                            id: removeSourceButton
                            anchors.right: parent.right
                            anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            glyphSource: "qrc:/app/icons/glyphs/x.svg"
                            description: t("action.remove")
                            onClicked: appViewModel.removeM3u8sSource(parent.index)
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Item { Layout.fillWidth: true }

                ModernButton {
                    text: t("action.cancel")
                    onClicked: m3u8sSourceDialog.reject()
                }

                ModernButton {
                    text: t("m3u8s.startCreating")
                    enabled: appViewModel.m3u8sSelectedSources.length > 0
                    onClicked: {
                        if (appViewModel.createM3u8sFromSelectedSources()) {
                            m3u8sSourceDialog.close()
                        }
                    }
                }
            }
        }

        onRejected: appViewModel.clearM3u8sSources()
    }

    ModernDialog {
        id: m3u8sWebDavDialog
        title: t("m3u8s.remoteFolderTitle")
        standardButtons: Dialog.Cancel
        parent: Overlay.overlay
        x: Math.max(0, Math.round((parent.width - width) / 2))
        y: Math.max(0, Math.round((parent.height - height) / 2))
        width: Math.min(root.width - 64, 640)
        height: Math.min(root.height - 48, 470)
        onOpened: {
            var services = appViewModel.m3u8sWebDavServices
            if (services.length > 0) {
                var selected = appViewModel.m3u8sWebDavServiceId
                if (selected.length === 0 || !services.some(function(item) { return item.id === selected }))
                    selected = services[0].id
                appViewModel.selectM3u8sWebDavService(selected)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: t("m3u8s.webDavService")
                color: theme.text
                font.pixelSize: 12
                font.bold: true
            }

            ModernComboBox {
                Layout.fillWidth: true
                textRole: "name"
                valueRole: "id"
                model: appViewModel.m3u8sWebDavServices
                currentIndex: {
                    var services = appViewModel.m3u8sWebDavServices
                    for (var i = 0; i < services.length; ++i)
                        if (services[i].id === appViewModel.m3u8sWebDavServiceId) return i
                    return services.length > 0 ? 0 : -1
                }
                onActivated: appViewModel.selectM3u8sWebDavService(model[index].id)
            }

            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: appViewModel.m3u8sWebDavPickerPath
                    color: theme.muted
                    elide: Text.ElideMiddle
                }
                ModernButton {
                    text: t("m3u8s.remoteBack")
                    enabled: !appViewModel.m3u8sWebDavPickerLoading
                        && appViewModel.m3u8sWebDavPickerPath.length > 0
                    onClicked: appViewModel.m3u8sWebDavBack()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: theme.input
                border.color: theme.border
                radius: 8

                BusyIndicator {
                    anchors.centerIn: parent
                    running: appViewModel.m3u8sWebDavPickerLoading
                    visible: running
                }

                ListView {
                    anchors.fill: parent
                    anchors.margins: 6
                    visible: !appViewModel.m3u8sWebDavPickerLoading
                    clip: true
                    model: appViewModel.m3u8sWebDavDirectories
                    spacing: 4
                    cacheBuffer: 200
                    reuseItems: true
                    pixelAligned: true
                    delegate: ModernButton {
                        required property int index
                        required property string name
                        width: ListView.view.width
                        text: name
                        onClicked: appViewModel.openM3u8sWebDavDirectory(index)
                    }
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ModernButton {
                    text: t("m3u8s.useRemoteFolder")
                    enabled: appViewModel.m3u8sWebDavServiceId.length > 0
                        && appViewModel.m3u8sWebDavPickerPath.length > 0
                        && !appViewModel.m3u8sWebDavPickerLoading
                    onClicked: {
                        appViewModel.useCurrentM3u8sWebDavDirectory()
                        m3u8sWebDavDialog.close()
                    }
                }
            }
        }
    }

    }

    Timer {
        id: windowControlsRevealTimer
        interval: 500
        repeat: false
        onTriggered: {
            if (windowControlsTopHover.hovered || windowControlsPanelHover.hovered) {
                root.windowControlsRevealed = true
            }
        }
    }

    Timer {
        id: windowControlsHideTimer
        interval: 260
        repeat: false
        onTriggered: {
            if (!windowControlsTopHover.hovered && !windowControlsPanelHover.hovered) {
                root.windowControlsRevealed = false
            }
        }
    }

    Item {
        id: windowControlsHoverZone
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 24
        z: 9002
        visible: root.embyWindowControlsHoverMode

        HoverHandler {
            id: windowControlsTopHover
            onHoveredChanged: {
                if (hovered) {
                    windowControlsHideTimer.stop()
                    windowControlsRevealTimer.restart()
                } else {
                    windowControlsRevealTimer.stop()
                    windowControlsHideTimer.restart()
                }
            }
        }

        DragHandler {
            id: embyPageWindowDrag
            target: null
            acceptedButtons: Qt.LeftButton
            enabled: root.embyWindowControlsHoverMode
            onActiveChanged: {
                if (active && root.visibility !== Window.FullScreen) {
                    windowAppearanceController.startSystemMove()
                }
            }
        }
    }

    Rectangle {
        id: windowControlsPanel
        visible: root.embyWindowControlsHoverMode || root.windowControlsShouldShow
        x: parent.width - width - 16
        y: root.embyWindowControlsHoverMode
            ? (root.windowControlsShouldShow ? 12 : -60)
            : (windowHeader.toolbarHeight - height) / 2
        width: root.embyWindowControlsHoverMode ? 164 : windowButtonRow.width + windowHeader.platePadding * 2
        height: root.embyWindowControlsHoverMode ? 48 : 38 + windowHeader.platePadding * 2
        radius: windowHeader.plateRadius
        opacity: root.embyWindowControlsHoverMode
            ? (root.windowControlsShouldShow ? 1 : 0) : 1
        enabled: root.embyWindowControlsHoverMode
            ? root.windowControlsShouldShow : true
        // Normal mode uses the shared header capsule. The immersive Emby reveal keeps its own
        // translucent fill because it has to stay legible over artwork.
        color: root.embyWindowControlsHoverMode
            ? (root.darkTheme
                ? Qt.rgba(0.059, 0.071, 0.090, 0.78)
                : Qt.rgba(1.0, 1.0, 1.0, 0.90))
            : windowHeader.plateFill
        border.width: 1
        border.color: root.embyWindowControlsHoverMode ? theme.border : windowHeader.plateBorder
        clip: true
        z: root.embyWindowControlsHoverMode ? 9003 : 9001

        Behavior on y {
            NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
        }

        Behavior on opacity {
            NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
        }

        HoverHandler {
            id: windowControlsPanelHover
            enabled: root.embyWindowControlsHoverMode && root.windowControlsRevealed
            onHoveredChanged: {
                if (hovered) {
                    windowControlsHideTimer.stop()
                    root.windowControlsRevealed = true
                } else {
                    windowControlsHideTimer.restart()
                }
            }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 2
            radius: root.embyWindowControlsHoverMode ? 14 : 1
            color: root.withAlpha(theme.primary, 0.72)
            visible: root.embyWindowControlsHoverMode
        }

        Row {
            id: windowButtonRow
            anchors.verticalCenter: parent.verticalCenter
            x: (parent.width - width) / 2

            WindowControlButton {
                controlType: "minimize"
                Accessible.name: t("window.minimize")
                ToolTip.text: t("window.minimize")
                onClicked: root.showMinimized()
            }

            WindowControlButton {
                controlType: root.visibility === Window.Maximized ? "restore" : "maximize"
                Accessible.name: root.visibility === Window.Maximized
                    ? t("window.restore") : t("window.maximize")
                ToolTip.text: Accessible.name
                onClicked: {
                    if (root.visibility === Window.Maximized) {
                        root.showNormal()
                    } else {
                        root.showMaximized()
                    }
                }
            }

            WindowControlButton {
                controlType: "close"
                Accessible.name: t("window.close")
                ToolTip.text: t("window.close")
                onClicked: root.close()
            }
        }
    }

    WindowResizeHandle {
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.top: parent.top
        height: 5
        edges: Qt.TopEdge
        cursorShape: Qt.SizeVerCursor
    }

    WindowResizeHandle {
        anchors.left: parent.left
        anchors.top: parent.top
        width: 8
        height: 8
        edges: Qt.LeftEdge | Qt.TopEdge
        cursorShape: Qt.SizeFDiagCursor
    }

    WindowResizeHandle {
        anchors.right: parent.right
        anchors.top: parent.top
        width: 8
        height: 8
        edges: Qt.RightEdge | Qt.TopEdge
        cursorShape: Qt.SizeBDiagCursor
    }

    WindowResizeHandle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 5
        edges: Qt.LeftEdge
        cursorShape: Qt.SizeHorCursor
    }

    WindowResizeHandle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 5
        edges: Qt.RightEdge
        cursorShape: Qt.SizeHorCursor
    }

    WindowResizeHandle {
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.bottom: parent.bottom
        height: 5
        edges: Qt.BottomEdge
        cursorShape: Qt.SizeVerCursor
    }

    WindowResizeHandle {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: 8
        height: 8
        edges: Qt.LeftEdge | Qt.BottomEdge
        cursorShape: Qt.SizeBDiagCursor
    }

    WindowResizeHandle {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: 8
        height: 8
        edges: Qt.RightEdge | Qt.BottomEdge
        cursorShape: Qt.SizeFDiagCursor
    }

    Item {
        id: serviceTransitionOverlay
        // The destination page can hide the custom title bar (the Emby
        // cinematic home does this).  Animate against the complete window so
        // the card never jumps when that top area changes height, and keep the
        // transition above the toolbar to consume input for its whole life.
        anchors.fill: parent
        z: 10000
        visible: false
        clip: true

        property bool hasSource: false
        property bool openPending: false
        // External services may need a short asynchronous activation step.
        // Keep the expanded card visible during that step so the click has an
        // immediate visual response instead of leaving the services page idle.
        property bool holdOpen: false
        property bool openFinished: false
        property bool releaseRequested: false
        // External activation owns the card-to-page transition until the
        // opaque surface is dismissed.  Keeping this separate from
        // `holdOpen` avoids a signal-order race: release clears holdOpen
        // before StackLayout receives currentIndexChanged.
        property bool suppressPageTransition: false
        property real sourceX: 0
        property real sourceY: 0
        property real sourceWidth: 0
        property real sourceHeight: 0
        property real sourceRadius: 14
        property color sourceAccent: theme.primary
        property string sourceTitle: ""
        property string sourceSubtitle: ""
        property string sourceType: ""
        // Poster mode (media cards): the growing surface is filled with the
        // source artwork instead of the brand tile, and the brand chrome
        // (halo/emblem/title column/wait spinner) stays hidden.
        property bool posterMode: false
        property url sourceImageUrl: ""

        function capturePoster(sourcePoster, title, subtitle) {
            if (!appViewModel.pageTransitionsEnabled || !sourcePoster
                    || !sourcePoster.visible) {
                return false
            }
            var topLeft = sourcePoster.mapToItem(serviceTransitionOverlay, 0, 0)
            sourceX = topLeft.x
            sourceY = topLeft.y
            sourceWidth = Math.max(1, sourcePoster.width)
            sourceHeight = Math.max(1, sourcePoster.height)
            sourceRadius = sourcePoster.radius !== undefined ? sourcePoster.radius : 12
            sourceAccent = theme.primary
            sourceTitle = title !== undefined ? title : ""
            sourceSubtitle = subtitle !== undefined ? subtitle : ""
            sourceImageUrl = sourcePoster.imageUrl
            posterMode = true
            hasSource = true
            return true
        }

        function openFromPoster(sourcePoster, title, subtitle) {
            if (!capturePoster(sourcePoster, title, subtitle)) {
                return false
            }
            openPending = false
            holdOpen = false
            openFinished = false
            releaseRequested = false
            suppressPageTransition = false
            openPrepared()
            return true
        }

        function captureSource(sourceCard) {
            if (!appViewModel.pageTransitionsEnabled || !sourceCard || !sourceCard.visible) {
                return
            }

            var topLeft = sourceCard.mapToItem(serviceTransitionOverlay, 0, 0)
            var bottomRight = sourceCard.mapToItem(serviceTransitionOverlay,
                sourceCard.width, sourceCard.height)
            sourceX = topLeft.x
            sourceY = topLeft.y
            sourceWidth = Math.max(1, bottomRight.x - topLeft.x)
            sourceHeight = Math.max(1, bottomRight.y - topLeft.y)
            sourceRadius = sourceCard.radius
            sourceAccent = sourceCard.accentColor
            sourceTitle = sourceCard.serviceName
            sourceSubtitle = sourceCard.metaText
            sourceType = sourceCard.serviceType
            hasSource = true
            return true
        }

        function prepareFromCard(sourceCard) {
            if (!captureSource(sourceCard)) {
                return false
            }
            openPending = false
            holdOpen = true
            openFinished = false
            releaseRequested = false
            suppressPageTransition = true
            openPrepared()
            return true
        }

        function openFromCard(sourceCard) {
            if (!captureSource(sourceCard)) {
                return false
            }
            openPending = false
            holdOpen = false
            openFinished = false
            releaseRequested = false
            suppressPageTransition = false
            openPrepared()
            return true
        }

        function maybeOpenPrepared() {
            if (holdOpen || !openPending || !hasSource
                || appViewModel.currentView === "services") {
                return
            }
            openPending = false
            holdOpen = false
            openFinished = false
            releaseRequested = false
            suppressPageTransition = false
            openPrepared()
        }

        function openPrepared() {

            openAnimation.stop()
            closeAnimation.stop()
            releaseAnimation.stop()
            openFinished = false
            expansionPoster.opacity = serviceTransitionOverlay.posterMode ? 1 : 0
            expansionSurface.x = sourceX
            expansionSurface.y = sourceY
            expansionSurface.width = sourceWidth
            expansionSurface.height = sourceHeight
            expansionSurface.cornerRadius = sourceRadius
            expansionSurface.opacity = 1
            visible = true
            openAnimation.start()
        }

        function maybeRelease() {
            if (!hasSource || !openFinished) {
                return
            }
            if (holdOpen && !releaseRequested) {
                return
            }
            // Home pages are incubated asynchronously.  Keep the opaque
            // surface in place until the selected loader has produced its
            // first usable item; otherwise a fast cached session can reveal
            // a blank page during the 150 ms fade.
            if (appViewModel.currentView === "home") {
                var homeLoader = root.useTraditionalMediaHome
                    ? traditionalHomeLoader : trendyHomeLoader
                if (homeLoader.status !== Loader.Ready
                        && homeLoader.status !== Loader.Error) {
                    return
                }
            }
            holdOpen = false
            releaseRequested = false
            releaseAnimation.stop()
            releaseAnimation.start()
        }

        function releasePrepared() {
            if (!hasSource) {
                return
            }
            // If the destination becomes ready while the card is still
            // expanding, wait for the geometry animation to finish.  Stopping
            // it here leaves a half-expanded rectangle and causes a visible
            // jump on fast/cached services.
            releaseRequested = true
            maybeRelease()
        }

        function closeToCard() {
            if (openPending) {
                appViewModel.serviceCardTransitionAborted()
                openPending = false
                holdOpen = false
                openFinished = false
                releaseRequested = false
                hasSource = false
                return
            }
            if (!hasSource || !appViewModel.pageTransitionsEnabled) {
                return
            }

            // If an external activation is still waiting for the expansion
            // barrier, closing the overlay must invalidate its pending
            // worker result as well.  Otherwise the defensive C++ fallback
            // could commit after this reverse animation has started.
            if (holdOpen) {
                appViewModel.serviceCardTransitionAborted()
            }

            openAnimation.stop()
            closeAnimation.stop()
            releaseAnimation.stop()
            holdOpen = false
            releaseRequested = false
            openFinished = false
            if (!visible || expansionSurface.opacity <= 0) {
                expansionSurface.opacity = 1
            }
            visible = true
            closeAnimation.start()
        }

        function finishTransition() {
            visible = false
            expansionSurface.opacity = 0
            suppressPageTransition = false
            // Poster transitions are one-shot: unlike service cards they must
            // survive no longer, or a later "back to services" would shrink
            // the surface into a stale poster rectangle.
            if (posterMode) {
                hasSource = false
                posterMode = false
                sourceImageUrl = ""
            }
        }

        function cancelTransition() {
            openAnimation.stop()
            closeAnimation.stop()
            releaseAnimation.stop()
            finishTransition()
            openPending = false
            holdOpen = false
            openFinished = false
            releaseRequested = false
            suppressPageTransition = false
            hasSource = false
            posterMode = false
        }

        Rectangle {
            id: expansionSurface
            property real cornerRadius: 14

            color: root.darkTheme ? "#191c20" : theme.surface
            radius: cornerRadius
            border.width: serviceTransitionOverlay.posterMode ? 0 : 1
            border.color: root.withAlpha(serviceTransitionOverlay.sourceAccent, 0.62)
            clip: true

            // Poster mode: the source artwork fills the growing surface (clipped
            // by the rounded Rectangle), so the click reads as the thumbnail
            // itself expanding outward toward the new page.
            Image {
                id: expansionPoster
                anchors.fill: parent
                source: serviceTransitionOverlay.sourceImageUrl
                fillMode: Image.PreserveAspectCrop
                asynchronous: false
                visible: serviceTransitionOverlay.posterMode && opacity > 0.001
                opacity: 0
            }

            // Mirrors ServiceCard: horizontal brand sheen plus the lower falloff, so the growing
            // tile keeps the wallet-card proportions all the way to the full-window surface.
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: Math.max(0, expansionSurface.cornerRadius - 1)
                visible: !serviceTransitionOverlay.posterMode
                color: "transparent"
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: root.withAlpha(serviceTransitionOverlay.sourceAccent, 0.0) }
                    GradientStop {
                        position: 0.45
                        color: root.withAlpha(serviceTransitionOverlay.sourceAccent,
                            root.darkTheme ? 0.05 : 0.03)
                    }
                    GradientStop {
                        position: 1.0
                        color: root.withAlpha(serviceTransitionOverlay.sourceAccent,
                            root.darkTheme ? 0.30 : 0.17)
                    }
                }
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: Math.max(0, expansionSurface.cornerRadius - 1)
                visible: !serviceTransitionOverlay.posterMode
                color: "transparent"
                gradient: Gradient {
                    orientation: Gradient.Vertical
                    GradientStop { position: 0.0; color: "#00000000" }
                    GradientStop { position: 0.5; color: root.darkTheme ? "#14000000" : "#00000000" }
                    GradientStop { position: 1.0; color: root.darkTheme ? "#66000000" : "#1A000000" }
                }
            }

            // Light pool under the emblem, matching the resting tile.  Fixed-size so the growing
            // surface never repaints it; it only follows the emblem.  The gradient fades to fully
            // transparent before the canvas edge, so it cannot poke past the rounded surface corner.
            Canvas {
                id: expansionHalo
                visible: !serviceTransitionOverlay.posterMode
                width: 340
                height: 340
                x: expansionEmblem.x + expansionEmblem.width / 2 - width / 2
                y: expansionEmblem.y + expansionEmblem.height / 2 - height / 2

                onPaint: {
                    var context = getContext("2d")
                    context.setTransform(1, 0, 0, 1, 0, 0)
                    context.clearRect(0, 0, width, height)
                    var accent = serviceTransitionOverlay.sourceAccent
                    var cx = width / 2
                    var cy = height / 2
                    var pool = context.createRadialGradient(cx, cy, 34, cx, cy, 170)
                    pool.addColorStop(0.0, root.withAlpha(accent, root.darkTheme ? 0.34 : 0.20))
                    pool.addColorStop(0.4, root.withAlpha(accent, root.darkTheme ? 0.13 : 0.07))
                    pool.addColorStop(1.0, root.withAlpha(accent, 0.0))
                    context.fillStyle = pool
                    context.fillRect(0, 0, width, height)

                    var hot = context.createRadialGradient(cx, cy, 0, cx, cy, 64)
                    hot.addColorStop(0.0, root.withAlpha(accent, root.darkTheme ? 0.52 : 0.30))
                    hot.addColorStop(0.6, root.withAlpha(accent, root.darkTheme ? 0.22 : 0.12))
                    hot.addColorStop(1.0, root.withAlpha(accent, 0.0))
                    context.fillStyle = hot
                    context.fillRect(0, 0, width, height)
                }

                Component.onCompleted: requestPaint()
                onVisibleChanged: if (visible) requestPaint()
            }

            ServiceTypeIcon {
                id: expansionEmblem
                visible: !serviceTransitionOverlay.posterMode
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: Math.round(parent.height * 0.09)
                anchors.rightMargin: Math.round(parent.width * 0.07)
                width: Math.min(62, Math.max(26, Math.round(parent.width * 0.155)))
                height: width
                markMode: true
                glyphRatio: 0.9
                serviceType: serviceTransitionOverlay.sourceType
            }

            Column {
                visible: !serviceTransitionOverlay.posterMode
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.right: expansionEmblem.left
                anchors.leftMargin: Math.round(parent.width * 0.07)
                anchors.rightMargin: 10
                anchors.topMargin: Math.round(parent.height * 0.10)
                spacing: 4
                opacity: Math.min(1, expansionSurface.width / 220)

                Label {
                    width: parent.width
                    text: serviceTransitionOverlay.sourceTitle
                    color: theme.text
                    font.pixelSize: Math.round(Math.min(20, Math.max(13,
                        expansionSurface.height * 0.115)))
                    font.bold: true
                    elide: Text.ElideRight
                }

                Label {
                    width: parent.width
                    visible: serviceTransitionOverlay.sourceSubtitle.length > 0
                    text: serviceTransitionOverlay.sourceSubtitle
                    color: theme.subtle
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
            }

            // Wait indicator for the held phase.  External activation and the first home fetch are
            // asynchronous and `holdOpen` keeps this surface opaque until they commit, which otherwise
            // leaves a silent full-window card for a second or more.  It only arms after the growth
            // animation finished plus a 300ms grace, so a cached service - which commits inside the
            // growth - never flashes a spinner, and the width term keeps the mark out of card-sized
            // surfaces where it would look like part of the tile.
            Item {
                id: expansionWait
                property bool held: serviceTransitionOverlay.holdOpen
                    && serviceTransitionOverlay.openFinished
                property bool elapsed: false
                readonly property real coverage: Math.max(0, Math.min(1,
                    (expansionSurface.width - 360) / 240))

                anchors.centerIn: parent
                width: 54
                height: 54
                visible: opacity > 0.001
                opacity: (held && elapsed ? 1 : 0) * coverage

                Behavior on opacity {
                    NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                }

                onHeldChanged: if (!held) elapsed = false

                Timer {
                    id: expansionWaitGate
                    interval: 300
                    running: expansionWait.held && !expansionWait.elapsed
                    onTriggered: expansionWait.elapsed = true
                }

                ThumbnailLoadingIcon {
                    anchors.centerIn: parent
                    iconSize: 45
                    accentColor: serviceTransitionOverlay.sourceAccent
                    backgroundVisible: false
                    running: serviceTransitionOverlay.visible && expansionWait.visible
                        && expansionWait.held
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: serviceTransitionOverlay.visible
            onClicked: {}
        }

        SequentialAnimation {
            id: openAnimation

            ParallelAnimation {
                NumberAnimation { target: expansionSurface; property: "x"; to: 0; duration: 390; easing.type: Easing.OutCubic }
                NumberAnimation { target: expansionSurface; property: "y"; to: 0; duration: 390; easing.type: Easing.OutCubic }
                NumberAnimation { target: expansionSurface; property: "width"; to: serviceTransitionOverlay.width; duration: 390; easing.type: Easing.OutCubic }
                NumberAnimation { target: expansionSurface; property: "height"; to: serviceTransitionOverlay.height; duration: 390; easing.type: Easing.OutCubic }
                NumberAnimation { target: expansionSurface; property: "cornerRadius"; to: 0; duration: 390; easing.type: Easing.OutCubic }
            }

            ScriptAction {
                script: {
                    serviceTransitionOverlay.openFinished = true
                    appViewModel.serviceCardTransitionExpanded()
                    serviceTransitionOverlay.maybeRelease()
                }
            }
        }

        SequentialAnimation {
            id: releaseAnimation

            NumberAnimation {
                target: expansionSurface
                property: "opacity"
                to: 0
                duration: 150
                easing.type: Easing.InCubic
            }

            ScriptAction {
                script: {
                    serviceTransitionOverlay.finishTransition()
                }
            }
        }

        SequentialAnimation {
            id: closeAnimation

            ParallelAnimation {
                NumberAnimation { target: expansionSurface; property: "x"; to: serviceTransitionOverlay.sourceX; duration: 390; easing.type: Easing.InOutCubic }
                NumberAnimation { target: expansionSurface; property: "y"; to: serviceTransitionOverlay.sourceY; duration: 390; easing.type: Easing.InOutCubic }
                NumberAnimation { target: expansionSurface; property: "width"; to: serviceTransitionOverlay.sourceWidth; duration: 390; easing.type: Easing.InOutCubic }
                NumberAnimation { target: expansionSurface; property: "height"; to: serviceTransitionOverlay.sourceHeight; duration: 390; easing.type: Easing.InOutCubic }
                NumberAnimation { target: expansionSurface; property: "cornerRadius"; to: serviceTransitionOverlay.sourceRadius; duration: 390; easing.type: Easing.InOutCubic }
            }

            NumberAnimation {
                target: expansionSurface
                property: "opacity"
                to: 0
                duration: 150
                easing.type: Easing.OutCubic
            }

            ScriptAction {
                script: {
                    serviceTransitionOverlay.finishTransition()
                    serviceTransitionOverlay.hasSource = false
                }
            }
        }
    }

    // Keep the library still behind both directions of the audio transition.
    // Only the music surface moves above the stack; the mpv item stays in place.
    Item {
        id: audioMotion
        objectName: "audioPlayerTransition"
        anchors.fill: parent
        z: 9000.5
        visible: travel.running
        readonly property bool moving: travel.running
        property real expansion: 1
        readonly property string view: appViewModel.currentView === "player"
                && appViewModel.webDavAudioPlaybackActive && expansion < 1
            ? (appViewModel.navidrome.active ? "navidrome" : "webdav") : appViewModel.currentView
        // The card reaches the window edges before the player chrome fades in.
        // In reverse, this leaves the library header covered until the title clears.
        function phase(start, end) {
            return Math.max(0, Math.min(1, (expansion - start) / (end - start)))
        }
        readonly property real controls: phase(0.78, 1)
        readonly property real backdrop: phase(0.68, 0.97)
        readonly property real card: phase(0, 0.78)
        readonly property real sleeve: phase(0.06, 0.94)

        function syncView() {
            const active = appViewModel.webDavAudioPlaybackActive
            const destination = active && appViewModel.currentView !== "player" ? 0 : 1
            travel.stop()
            if (!active || !appViewModel.pageTransitionsEnabled || !root.visible
                    || expansion === destination) {
                expansion = destination
                return
            }
            travel.to = destination
            travel.duration = Math.round((destination ? 420 : 360) * Math.abs(destination - expansion))
            travel.start()
        }

        NumberAnimation {
            id: travel
            target: audioMotion
            property: "expansion"
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.32, 0, 0.18, 1, 1, 1]
            onFinished: if (to === 1) playerPageInstance.forceActiveFocus()
        }

        Rectangle {
            readonly property real remaining: 1 - audioMotion.card
            x: webDavAudioMiniPlayer.x * remaining
            y: (mainPageRoot.y + webDavAudioMiniPlayer.y) * remaining
            width: parent.width + (webDavAudioMiniPlayer.width - parent.width) * remaining
            height: parent.height + (webDavAudioMiniPlayer.height - parent.height) * remaining
            radius: webDavAudioMiniPlayer.corner * remaining
            gradient: webDavAudioMiniPlayer.surfaceGradient
            opacity: audioMotion.phase(0, 0.14)
        }
        MouseArea {
            z: 10
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = true
        }
    }

    Rectangle {
        id: mainPageRoot
        anchors.fill: parent
        anchors.topMargin: windowHeader.height
        color: theme.bg

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: root.playerImmersive || appViewModel.currentView === "details"
                || audioMotion.view === "player" || root.immersiveMediaHome ? 0 : 26
            anchors.topMargin: root.playerImmersive || appViewModel.currentView === "details"
                || audioMotion.view === "player" || root.immersiveMediaHome ? 0
                : (root.usesMacUnifiedTitleBar ? 12 : 26)
            spacing: root.playerImmersive || appViewModel.currentView === "details"
                || audioMotion.view === "player" || root.immersiveMediaHome ? 0 : 16

            StackLayout {
                id: pageStack
                Layout.fillWidth: true
                Layout.fillHeight: true
                property int previousIndex: -1
                property bool transitionReady: false
                readonly property int playerViewIndex: 5
                readonly property int settingsViewIndex: 15
                // Slide geometry for the shared page transition. StackLayout swaps pages
                // instantly and an Item cannot animate itself away (it has no exit
                // transition), so the movement has to live on the stack itself and be
                // re-tuned per destination.
                property real slideDistance: 40
                property int slideDuration: 360
                property real slideStartOpacity: 0.15
                property real slideVertical: 8
                property real slideScale: 0.985
                currentIndex: appViewModel.currentView === "services" ? 0
                    : appViewModel.currentView === "home" ? 1
                    : appViewModel.currentView === "library" ? 2
                    : appViewModel.currentView === "search" ? 3
                    : appViewModel.currentView === "details" ? 4
                    : audioMotion.view === "player" ? playerViewIndex
                    : appViewModel.currentView === "iptv" ? 6
                    : audioMotion.view === "webdav" ? 7
                    : appViewModel.currentView === "transfers" ? 8
                    : appViewModel.currentView === "history" ? 9
                    : appViewModel.currentView === "scheduledTasks" ? 10
                    : appViewModel.currentView === "local" ? 11
                    : appViewModel.currentView === "link" ? 12
                    : appViewModel.currentView === "globalHistory" ? 13
                    : appViewModel.currentView === "m3u8sManager" ? 14
                    : appViewModel.currentView === "encryptedHlsRestore" ? 16
                    : audioMotion.view === "navidrome" ? 17
                    : 15

                transform: [
                    Translate {
                        id: pageTransitionOffset
                    },
                    Scale {
                        id: pageTransitionScale
                        origin.x: pageStack.width / 2
                        origin.y: pageStack.height / 2
                    }
                ]

                function resetTransition() {
                    pageEnterAnimation.stop()
                    pageStack.opacity = 1
                    pageTransitionOffset.x = 0
                    pageTransitionOffset.y = 0
                    pageTransitionScale.xScale = 1
                    pageTransitionScale.yScale = 1
                }

                function playTransition() {
                    var nextIndex = pageStack.currentIndex
                    var fromIndex = pageStack.previousIndex
                    var direction = fromIndex < 0 || nextIndex >= fromIndex ? 1 : -1
                    pageStack.previousIndex = nextIndex

                    if (!pageStack.transitionReady) {
                        return
                    }

                    // An external service already has the card-to-page
                    // geometry transition covering the page.  Starting a
                    // second StackLayout animation only after the async
                    // activation completes makes the page move underneath
                    // the 150 ms fade, so leave that destination stable.
                    if (serviceTransitionOverlay.suppressPageTransition
                            && serviceTransitionOverlay.hasSource) {
                        pageStack.resetTransition()
                        return
                    }

                    // The embedded video surface and player chrome are native windows. They
                    // cannot follow a Qt Quick parent transform, so keep their global geometry
                    // stable while entering the player page.
                    if (nextIndex === pageStack.playerViewIndex) {
                        pageStack.resetTransition()
                        Qt.callLater(playerPageInstance.raiseChromeWindows)
                        return
                    }

                    if (!appViewModel.pageTransitionsEnabled
                            || (fromIndex === playerViewIndex && appViewModel.webDavAudioPlaybackActive)) {
                        pageStack.resetTransition()
                        return
                    }

                    // Going to and from settings reads as a horizontal fly: the settings
                    // page is the last index in the stack, so `direction` already pushes it
                    // in from the right and brings the previous page back from the left.
                    if (nextIndex === pageStack.settingsViewIndex
                            || fromIndex === pageStack.settingsViewIndex) {
                        pageStack.slideDistance = Math.max(220, pageStack.width * 0.45)
                        pageStack.slideDuration = 380
                        pageStack.slideStartOpacity = 0
                        pageStack.slideVertical = 0
                        pageStack.slideScale = 1
                    } else {
                        pageStack.slideDistance = 40
                        pageStack.slideDuration = 360
                        pageStack.slideStartOpacity = 0.15
                        pageStack.slideVertical = 8
                        pageStack.slideScale = 0.985
                    }

                    pageEnterAnimation.stop()
                    pageStack.opacity = pageStack.slideStartOpacity
                    pageTransitionOffset.x = direction * pageStack.slideDistance
                    pageTransitionOffset.y = pageStack.slideVertical
                    pageTransitionScale.xScale = pageStack.slideScale
                    pageTransitionScale.yScale = pageStack.slideScale
                    pageEnterAnimation.start()
                }

                onCurrentIndexChanged: pageStack.playTransition()
                Component.onCompleted: {
                    pageStack.previousIndex = pageStack.currentIndex
                    pageStack.transitionReady = true
                    pageStack.resetTransition()
                }

                ParallelAnimation {
                    id: pageEnterAnimation

                    NumberAnimation {
                        target: pageStack
                        property: "opacity"
                        to: 1
                        duration: Math.round(pageStack.slideDuration * 0.7)
                        easing.type: Easing.OutCubic
                    }

                    NumberAnimation {
                        target: pageTransitionOffset
                        properties: "x,y"
                        to: 0
                        duration: pageStack.slideDuration
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.0
                    }

                    NumberAnimation {
                        target: pageTransitionScale
                        properties: "xScale,yScale"
                        to: 1
                        duration: Math.round(pageStack.slideDuration * 0.93)
                        easing.type: Easing.OutCubic
                    }
                }

                Item {
                    Flickable {
                    id: servicePage
                    // The page has outer margins, so a small bleed area lets edge-card
                    // shadows render without changing the original card dimensions.
                    readonly property real hoverBleed: 16
                    readonly property real layoutWidth: Math.max(0, width - 2 * hoverBleed)
                    x: -hoverBleed
                    width: parent.width + 2 * hoverBleed
                    height: parent.height
                    // 100% retains the original responsive card geometry. Other values change
                    // the tile size directly, then fit as many whole tiles as the page allows.
                    readonly property int baseCardColumnCount: layoutWidth < 700 ? 2
                        : layoutWidth < 1000 ? 3 : layoutWidth < 1400 ? 4 : 5
                    readonly property real cardSpacing: 18
                    readonly property real cardRowSpacing: 28
                    readonly property real baseCardWidth: Math.max(0,
                        (layoutWidth + cardSpacing) / baseCardColumnCount - cardSpacing)
                    readonly property real cardWidth: Math.min(layoutWidth,
                        baseCardWidth * appViewModel.serviceCardSizePercent / 100)
                    readonly property int cardColumnCount: appViewModel.serviceCardSizePercent === 100
                        ? baseCardColumnCount
                        : Math.max(1, Math.floor((layoutWidth + cardSpacing + 0.01)
                            / (cardWidth + cardSpacing)))
                    readonly property real cardCellWidth: cardWidth + cardSpacing
                    readonly property real cardsRowWidth: cardColumnCount * cardCellWidth - cardSpacing
                    readonly property real cardHeight: Math.round(Math.max(150,
                        baseCardWidth / 1.7) * appViewModel.serviceCardSizePercent / 100)

                    // Two rows of poster tiles already exceed a 780px window, so the whole home
                    // flow scrolls instead of clipping the last row.
                    contentWidth: width
                    contentHeight: Math.max(height, serviceHomeColumn.implicitHeight)
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    // Card reordering drags the tile itself.  Letting the page flick consume the
                    // same gesture would turn a reorder into a scroll, so in edit mode the page is
                    // scrolled with the vertical scrollbar instead of by dragging the content.
                    interactive: !appViewModel.editingServices

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    ColumnLayout {
                        id: serviceHomeColumn
                        x: servicePage.hoverBleed
                        width: servicePage.layoutWidth
                        height: Math.max(implicitHeight, servicePage.height)
                        spacing: servicePage.cardRowSpacing

                        GridLayout {
                            Layout.preferredWidth: Math.min(5, servicePage.cardColumnCount)
                                * servicePage.cardCellWidth - servicePage.cardSpacing
                            Layout.leftMargin: Math.max(0,
                                (servicePage.layoutWidth - servicePage.cardsRowWidth) / 2)
                            Layout.alignment: Qt.AlignLeft
                            columns: servicePage.cardColumnCount
                            columnSpacing: servicePage.cardSpacing
                            rowSpacing: servicePage.cardRowSpacing

                            ServiceCard {
                                hoverColumn: 0
                                hoverColumnCount: servicePage.cardColumnCount
                                Layout.minimumWidth: servicePage.cardWidth
                                Layout.preferredWidth: servicePage.cardWidth
                                Layout.maximumWidth: servicePage.cardWidth
                                Layout.minimumHeight: servicePage.cardHeight
                                Layout.preferredHeight: servicePage.cardHeight
                                Layout.maximumHeight: servicePage.cardHeight
                                editing: false
                                serviceName: t("local.title")
                                serviceType: "Local"
                                host: t("local.subtitle")
                                leadingStatusText: t("local.builtIn")
                                leadingStatusColor: theme.success
                                trailingStatusText: t("local.folderCount").arg(appViewModel.localMediaRoots.count)
                                trailingStatusColor: theme.primary
                                onActivated: root.openServiceFromCard(sourceCard, function() {
                                    appViewModel.openLocalMedia()
                                })
                            }

                            ServiceCard {
                                hoverColumn: 1 % servicePage.cardColumnCount
                                hoverColumnCount: servicePage.cardColumnCount
                                Layout.minimumWidth: servicePage.cardWidth
                                Layout.preferredWidth: servicePage.cardWidth
                                Layout.maximumWidth: servicePage.cardWidth
                                Layout.minimumHeight: servicePage.cardHeight
                                Layout.preferredHeight: servicePage.cardHeight
                                Layout.maximumHeight: servicePage.cardHeight
                                editing: false
                                serviceName: t("link.title")
                                serviceType: "Link"
                                host: t("link.subtitle")
                                leadingStatusText: t("local.builtIn")
                                leadingStatusColor: theme.success
                                trailingStatusText: t("link.protocols")
                                trailingStatusColor: root.serviceAccentColor("Link")
                                onActivated: root.openServiceFromCard(sourceCard, function() {
                                    appViewModel.openLinkPlayback()
                                })
                            }

                            ServiceCard {
                                hoverColumn: 2 % servicePage.cardColumnCount
                                hoverColumnCount: servicePage.cardColumnCount
                                Layout.minimumWidth: servicePage.cardWidth
                                Layout.preferredWidth: servicePage.cardWidth
                                Layout.maximumWidth: servicePage.cardWidth
                                Layout.minimumHeight: servicePage.cardHeight
                                Layout.preferredHeight: servicePage.cardHeight
                                Layout.maximumHeight: servicePage.cardHeight
                                editing: false
                                serviceName: t("globalHistory.title")
                                serviceType: "History"
                                host: t("globalHistory.cardSubtitle")
                                leadingStatusText: t("local.builtIn")
                                leadingStatusColor: theme.success
                                trailingStatusText: t("globalHistory.localIndex")
                                trailingStatusColor: root.serviceAccentColor("History")
                                onActivated: root.openServiceFromCard(sourceCard, function() {
                                    appViewModel.openGlobalHistory()
                                })
                            }

                            ServiceCard {
                                hoverColumn: 3 % servicePage.cardColumnCount
                                hoverColumnCount: servicePage.cardColumnCount
                                Layout.minimumWidth: servicePage.cardWidth
                                Layout.preferredWidth: servicePage.cardWidth
                                Layout.maximumWidth: servicePage.cardWidth
                                Layout.minimumHeight: servicePage.cardHeight
                                Layout.preferredHeight: servicePage.cardHeight
                                Layout.maximumHeight: servicePage.cardHeight
                                editing: false
                                serviceName: t("m3u8s.title")
                                serviceType: "M3u8s"
                                host: t("m3u8s.cardSubtitle")
                                leadingStatusText: t("local.builtIn")
                                leadingStatusColor: theme.success
                                trailingStatusText: t("m3u8s.packageCount").arg(appViewModel.tsslPackages.totalCount)
                                trailingStatusColor: root.serviceAccentColor("M3u8s")
                                onActivated: root.openServiceFromCard(sourceCard, function() {
                                    appViewModel.openM3u8sManager()
                                })
                            }

                            ServiceCard {
                                hoverColumn: 4 % servicePage.cardColumnCount
                                hoverColumnCount: servicePage.cardColumnCount
                                Layout.minimumWidth: servicePage.cardWidth
                                Layout.preferredWidth: servicePage.cardWidth
                                Layout.maximumWidth: servicePage.cardWidth
                                Layout.minimumHeight: servicePage.cardHeight
                                Layout.preferredHeight: servicePage.cardHeight
                                Layout.maximumHeight: servicePage.cardHeight
                                editing: false
                                serviceName: t("restore.title")
                                serviceType: "Restore"
                                host: t("restore.cardSubtitle")
                                leadingStatusText: t("local.builtIn")
                                leadingStatusColor: theme.success
                                trailingStatusText: appViewModel.encryptedHlsRestore.running
                                    ? t("restore.cardWorking").arg(Math.round(appViewModel.encryptedHlsRestore.progress * 100))
                                    : "M3U8S/SP"
                                trailingStatusColor: root.serviceAccentColor("Restore")
                                onActivated: root.openServiceFromCard(sourceCard, function() {
                                    appViewModel.openEncryptedHlsRestore()
                                })
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: serviceGrid.contentHeight
                            Layout.preferredHeight: serviceGrid.contentHeight

                            GridView {
                                id: serviceGrid
                                x: (parent.width - servicePage.cardsRowWidth) / 2
                                anchors.top: parent.top
                                width: servicePage.cardColumnCount * servicePage.cardCellWidth
                                height: contentHeight
                                interactive: false
                                boundsBehavior: Flickable.StopAtBounds
                                model: appViewModel.services
                                cellWidth: servicePage.cardCellWidth
                                cellHeight: servicePage.cardHeight + servicePage.cardRowSpacing
                                cacheBuffer: cellHeight * 2
                                reuseItems: true
                                pixelAligned: true
                                displaced: Transition {
                                    NumberAnimation { properties: "x,y"; duration: 160; easing.type: Easing.OutCubic }
                                }

                                delegate: ServiceCard {
                                    hoverColumn: index % servicePage.cardColumnCount
                                    hoverColumnCount: servicePage.cardColumnCount
                                    width: servicePage.cardWidth
                                    height: servicePage.cardHeight
                                    editing: appViewModel.editingServices
                                    serviceName: model.name
                                    serviceType: model.serviceType
                                    username: model.username
                                    host: model.serviceType === "IPTV"
                                        ? ""
                                        : (model.host.length > 0 ? model.host : model.baseUrl)
                                    autoLogin: model.autoLogin
                                    hasSession: model.hasSession
                                    privateMode: model.privateMode
                                    dragIndex: index
                                    loading: appViewModel.loadingServiceCardId === model.cardId
                                    onActivated: root.prepareExternalServiceFromCard(sourceCard, function() {
                                        appViewModel.selectServiceCard(index)
                                    })
                                    onEditRequested: {
                                        appViewModel.editServiceCard(index)
                                        serviceDialog.open()
                                    }
                                    onDeleteRequested: {
                                        root.pendingDeleteRow = index
                                        deleteLocalDataCheck.checked = true
                                        deleteDialog.open()
                                    }
                                    onDragStarted: root.dragFromRow = index
                                    onDroppedOn: function(toRow) {
                                        if (root.dragFromRow >= 0 && root.dragFromRow !== toRow) {
                                            appViewModel.moveServiceCardTo(root.dragFromRow, toRow)
                                        }
                                        root.dragFromRow = -1
                                    }
                                    onDragEnded: root.dragFromRow = -1
                                }
                            }

                            ColumnLayout {
                                anchors.centerIn: parent
                                spacing: 12
                                visible: serviceGrid.count === 0

                                Label {
                                    text: appViewModel.privacyMode ? t("privacy.noCards") : t("empty.noServices")
                                    color: theme.text
                                    font.pixelSize: 20
                                    font.bold: true
                                }

                                ModernButton {
                                    text: appViewModel.privacyMode ? t("privacy.editCards") : t("empty.addService")
                                    onClicked: {
                                        if (appViewModel.privacyMode) {
                                            appViewModel.refreshPrivacyCards()
                                            privacyCardsDialog.open()
                                        } else {
                                            appViewModel.beginAddServiceCard()
                                            serviceDialog.open()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                }

                Item {
                    id: homePage
                    readonly property bool trendyLayout: !root.traditionalHomeSelected
                    property var featuredModel: appViewModel.recommendedItems.count > 0
                        ? appViewModel.recommendedItems : appViewModel.continueItems
                    property bool showingRecommendations: appViewModel.recommendedItems.count > 0
                    property int featuredCount: featuredModel ? featuredModel.count : 0
                    property bool showInitialLoading: appViewModel.homeLoading
                        && appViewModel.continueItems.count === 0
                        && appViewModel.recommendedItems.count === 0
                        && appViewModel.libraries.count === 0
                    property int featuredIndex: 0
                    property Item trendySearchButton: trendyHomeLoader.item
                        ? trendyHomeLoader.item.searchButton : null
                    readonly property real trendySearchButtonWidth: trendySearchButton
                        ? trendySearchButton.width : 46
                    readonly property real trendySearchButtonHeight: trendySearchButton
                        ? trendySearchButton.height : 46

                    Timer {
                        id: featuredTimer
                        interval: 10000
                        repeat: true
                        running: homePage.visible && homePage.trendyLayout
                            && homePage.featuredCount > 1
                        onTriggered: {
                            homePage.featuredIndex = (homePage.featuredIndex + 1)
                                % Math.min(8, homePage.featuredCount)
                        }
                    }

                    function resetFeatured() {
                        featuredIndex = 0
                        if (featuredTimer.running) featuredTimer.restart()
                    }
                    onFeaturedModelChanged: Qt.callLater(resetFeatured)
                    Connections {
                        target: homePage.featuredModel
                        function onModelReset() { Qt.callLater(homePage.resetFeatured) }
                        function onCountChanged() {
                            if (homePage.featuredCount <= 0) {
                                homePage.featuredIndex = 0
                            } else if (homePage.featuredIndex >= Math.min(8, homePage.featuredCount)) {
                                homePage.featuredIndex = 0
                            }
                        }
                    }

                    Popup {
                        id: homeSearchPopup
                        x: {
                            if (!homePage.trendySearchButton) {
                                return Math.max(16, homePage.width - width - 32)
                            }
                            var buttonPosition = homePage.trendySearchButton.mapToItem(homePage, 0, 0)
                            return Math.max(16,
                                buttonPosition.x + homePage.trendySearchButtonWidth - width)
                        }
                        y: {
                            if (!homePage.trendySearchButton) {
                                return 20
                            }
                            var buttonPosition = homePage.trendySearchButton.mapToItem(homePage, 0, 0)
                            return buttonPosition.y + (homePage.trendySearchButtonHeight - height) / 2
                        }
                        readonly property real expandedWidth: Math.min(460,
                            Math.max(240, homePage.width - 48))
                        readonly property real expandedHeight: 66
                        width: expandedWidth
                        height: expandedHeight
                        padding: 12
                        clip: true
                        modal: false
                        focus: true
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                        z: 30

                        enter: Transition {
                            ParallelAnimation {
                                NumberAnimation {
                                    property: "opacity"
                                    from: 0
                                    to: 1
                                    duration: 220
                                    easing.type: Easing.OutCubic
                                }
                                NumberAnimation {
                                    property: "width"
                                    from: homePage.trendySearchButtonWidth
                                    to: homeSearchPopup.expandedWidth
                                    duration: 220
                                    easing.type: Easing.OutCubic
                                }
                                NumberAnimation {
                                    property: "height"
                                    from: homePage.trendySearchButtonHeight
                                    to: homeSearchPopup.expandedHeight
                                    duration: 220
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }

                        exit: Transition {
                            ParallelAnimation {
                                NumberAnimation {
                                    property: "opacity"
                                    from: 1
                                    to: 0
                                    duration: 170
                                    easing.type: Easing.InCubic
                                }
                                NumberAnimation {
                                    property: "width"
                                    from: homeSearchPopup.expandedWidth
                                    to: homePage.trendySearchButtonWidth
                                    duration: 150
                                    easing.type: Easing.InCubic
                                }
                                NumberAnimation {
                                    property: "height"
                                    from: homeSearchPopup.expandedHeight
                                    to: homePage.trendySearchButtonHeight
                                    duration: 150
                                    easing.type: Easing.InCubic
                                }
                            }
                        }

                        background: Rectangle {
                            radius: 14
                            color: root.withAlpha(theme.surface, darkTheme ? 0.97 : 0.99)
                            border.color: root.withAlpha(theme.primary, 0.52)
                            border.width: 1
                        }

                        contentItem: MediaServerSearchBar {}

                        onOpened: Qt.callLater(function() {
                            if (homeSearchPopup.contentItem) {
                                homeSearchPopup.contentItem.focusInput()
                            }
                        })
                    }

                    Connections {
                        target: appViewModel
                        function onCurrentViewChanged() {
                            if (homeSearchPopup.visible && appViewModel.currentView !== "home") {
                                homeSearchPopup.close()
                            }
                        }
                    }

                    Loader {
                        id: trendyHomeLoader
                        anchors.fill: parent
                        // Stay alive while logged in (not only while visible):
                        // returning from details/library/search used to destroy
                        // and asynchronously rebuild the whole home tree, which
                        // flashed the loading panel on top of cached data. The
                        // cache-first VM flow now revalidates in the background
                        // instead (see AppViewModel::setCurrentView).
                        active: appViewModel.loggedIn && homePage.trendyLayout
                        asynchronous: true
                        visible: status === Loader.Ready
                        onStatusChanged: serviceTransitionOverlay.maybeRelease()
                        opacity: homePage.showInitialLoading ? 0.24 : 1

                        Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

                        sourceComponent: Component {
                            Flickable {
                                id: homeFlick
                                property alias searchButton: homeSearchButton
                                contentWidth: width
                                contentHeight: homeContent.height
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds

                                Item {
                                    id: homeContent
                                    width: homeFlick.width
                                    height: Math.max(homeFlick.height, homeHero.height + homeSections.implicitHeight + 42)

                            PosterAtmosphere {
                                id: atmosphere
                                anchors.fill: parent
                                heroHeight: homeHero.height
                                artwork: homeHero.incoming ? homeHero.incoming.artwork
                                    : homeHero.current ? homeHero.current.artwork : null
                                transitionMs: 840
                                onSampleReady: homeHero.reveal()
                            }

                            Item {
                                id: homeHero
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                height: homePage.featuredCount === 0 ? 218 : Math.max(346, Math.min(620, homePage.height * 0.58))
                                clip: true

                                property Item current: null
                                property Item incoming: null
                                property real blend: 0
                                readonly property Item caption: current && blend < 0.5 ? current : incoming || current
                                readonly property var entry: caption ? caption.entry : ({})

                                // Keep both layers stable during a dissolve. Rapid clicks only
                                // change the destination of the next handoff.
                                function requestPoster() {
                                    if (!visible || dissolve.running) return
                                    const next = slides.itemAt(homePage.featuredIndex)
                                    incoming = next === current ? null : next
                                }

                                function reveal() {
                                    if (!incoming || dissolve.running) return
                                    if (atmosphere.duration > 0) dissolve.start()
                                    else finishPoster()
                                }

                                function finishPoster() {
                                    current = incoming
                                    incoming = null
                                    blend = 0
                                    Qt.callLater(requestPoster)
                                }

                                onVisibleChanged: if (visible) Qt.callLater(requestPoster)
                                Connections {
                                    target: homePage
                                    function onFeaturedIndexChanged() { homeHero.requestPoster() }
                                }
                                NumberAnimation {
                                    id: dissolve
                                    target: homeHero
                                    property: "blend"
                                    from: 0
                                    to: 1
                                    duration: atmosphere.duration
                                    easing.type: Easing.InOutCubic
                                    onFinished: homeHero.finishPoster()
                                }

                                Item {
                                    anchors.fill: parent
                                    Repeater {
                                        id: slides
                                        model: homePage.featuredModel
                                        onItemAdded: Qt.callLater(homeHero.requestPoster)
                                        onItemRemoved: (index, item) => {
                                            if (item !== homeHero.current && item !== homeHero.incoming) return
                                            dissolve.stop()
                                            homeHero.current = null
                                            homeHero.incoming = null
                                            homeHero.blend = 0
                                            Qt.callLater(homeHero.requestPoster)
                                        }

                                        delegate: Item {
                                            id: slide
                                            readonly property int row: index
                                            readonly property var entry: model
                                            readonly property bool entering: homeHero.incoming === slide
                                            readonly property bool active: homeHero.current === slide
                                            property alias artwork: heroArtwork
                                            anchors.fill: parent
                                            z: entering ? 1 : 0
                                            // An opaque base avoids a dark flash at mid-transition.
                                            // Fade the base out only if the new artwork is missing.
                                            // The software renderer skips fully transparent subtrees,
                                            // including the image node needed for palette sampling.
                                            opacity: entering ? Math.max(atmosphere.softwareFade ? 1 / 255 : 0, homeHero.blend)
                                                : active && homeHero.incoming && homeHero.incoming.artwork.status !== Image.Ready
                                                    ? 1 - homeHero.blend : 1
                                            scale: entering ? 1 + 0.045 * (1 - homeHero.blend)
                                                : active ? 1 + 0.018 * homeHero.blend : 1

                                            Image {
                                                id: heroArtwork
                                                anchors.fill: parent
                                                sourceSize.width: 1920
                                                source: slide.active || slide.entering
                                                    ? model.backdropImageUrl || model.continueImageUrl || "" : ""
                                                fillMode: Image.PreserveAspectCrop
                                                asynchronous: true
                                                cache: true
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    gradient: Gradient {
                                        orientation: Gradient.Horizontal
                                        GradientStop { position: 0.0; color: root.withAlpha(atmosphere.shadowTint, 0.94) }
                                        GradientStop { position: 0.43; color: root.withAlpha(atmosphere.shadowTint, 0.61) }
                                        GradientStop { position: 0.9; color: root.withAlpha(atmosphere.shadowTint, 0) }
                                    }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    gradient: Gradient {
                                        GradientStop { position: 0.0; color: "#660c0d11" }
                                        GradientStop { position: 0.48; color: "#040c0d11" }
                                        GradientStop { position: 0.74; color: root.withAlpha(atmosphere.shadowTint, 0.22) }
                                        GradientStop { position: 1.0; color: root.withAlpha(atmosphere.shadowTint, 0.48) }
                                    }
                                }

                                Loader {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: atmosphere.fadeHeight
                                    sourceComponent: atmosphere.fadeComponent
                                }

                                ColumnLayout {
                                    id: heroCaption
                                    visible: !!homeHero.caption
                                    opacity: homeHero.current ? Math.abs(1 - 2 * homeHero.blend) : homeHero.blend
                                    transform: Translate {
                                        y: (homeHero.caption === homeHero.current ? -10 : 14) * (1 - heroCaption.opacity)
                                    }
                                    anchors.left: parent.left
                                    anchors.bottom: parent.bottom
                                    anchors.leftMargin: theme.mediaGutter
                                    anchors.bottomMargin: 40
                                    width: Math.min(600, parent.width * 0.50)
                                    spacing: homeHero.height < 410 ? 8 : 12

                                    Label {
                                        Layout.fillWidth: true
                                        text: homeHero.entry.seriesName || homeHero.entry.name || ""
                                        color: "#ffffff"
                                        font.pixelSize: Math.round(Math.max(36, Math.min(56, homeHero.width * 0.041)))
                                        font.bold: true
                                        font.letterSpacing: -0.6
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: homeHero.height < 480 ? 1 : 2
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        visible: !!homeHero.entry.name && !!homeHero.entry.seriesName
                                            && homeHero.entry.name !== homeHero.entry.seriesName
                                        text: homeHero.entry.name || ""
                                        color: "#edf1f6"
                                        font.pixelSize: 17
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 9

                                        Label {
                                            visible: !!homeHero.entry.communityRating
                                            text: "★ " + homeHero.entry.communityRating
                                            color: theme.mediaAccent
                                            font.pixelSize: 14
                                            font.bold: true
                                        }
                                        Label {
                                            visible: !!homeHero.entry.productionYear
                                            text: homeHero.entry.productionYear || ""
                                            color: "#e7ebf1"
                                            font.pixelSize: 14
                                        }
                                        Label {
                                            visible: !!homeHero.entry.officialRating
                                            text: homeHero.entry.officialRating || ""
                                            color: "#e7ebf1"
                                            font.pixelSize: 12
                                            leftPadding: 7
                                            rightPadding: 7
                                            background: Rectangle {
                                                radius: 5
                                                color: "#33000000"
                                                border.color: "#80ffffff"
                                            }
                                        }
                                        Label {
                                            visible: !!homeHero.entry.runTime
                                            text: homeHero.entry.runTime || ""
                                            color: "#e7ebf1"
                                            font.pixelSize: 14
                                        }
                                        Label {
                                            visible: appViewModel.formatSeasonEpisode(
                                                homeHero.entry.parentIndexNumber || "", homeHero.entry.indexNumber || "").length > 0
                                            text: appViewModel.formatSeasonEpisode(
                                                homeHero.entry.parentIndexNumber || "", homeHero.entry.indexNumber || "")
                                            color: "#e7ebf1"
                                            font.pixelSize: 14
                                        }
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        visible: !!homeHero.entry.overview
                                        text: homeHero.entry.overview || ""
                                        color: "#E0E1E5"
                                        font.pixelSize: 14
                                        lineHeight: 1.18
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: homeHero.height < 480 ? 2 : 3
                                        elide: Text.ElideRight
                                    }

                                    MediaActionButton {
                                        Layout.topMargin: 6
                                        text: t("action.viewDetails")
                                        onClicked: {
                                            if (homePage.showingRecommendations) {
                                                appViewModel.openRecommendedItem(homeHero.caption.row)
                                            } else {
                                                appViewModel.openContinueItem(homeHero.caption.row)
                                            }
                                        }
                                    }
                                }

                                RowLayout {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.leftMargin: Math.max(theme.mediaGutter, root.macTrafficLightsInset)
                                    anchors.rightMargin: theme.mediaGutter
                                    height: 82
                                    spacing: 16

                                    Button {
                                        id: serverHomeButton
                                        Layout.preferredWidth: Math.min(220, implicitWidth)
                                        Layout.preferredHeight: 46
                                        leftPadding: 14
                                        rightPadding: 16
                                        text: appViewModel.currentServerName
                                        onClicked: appViewModel.backToServices()

                                        contentItem: RowLayout {
                                            spacing: 8

                                            Label {
                                                text: "\u2190"
                                                color: "#ffffff"
                                                font.pixelSize: 19
                                                font.bold: true
                                                Layout.alignment: Qt.AlignVCenter
                                            }

                                            ServiceTypeIcon {
                                                Layout.preferredWidth: 26
                                                Layout.preferredHeight: 26
                                                serviceType: appViewModel.serviceType
                                                markMode: true
                                                glyphRatio: 0.95
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: serverHomeButton.text
                                                color: "#ffffff"
                                                font.pixelSize: 14
                                                font.bold: true
                                                elide: Text.ElideRight
                                            }
                                        }

                                        background: Rectangle {
                                            radius: height / 2
                                            color: serverHomeButton.down ? "#dc141417"
                                                : serverHomeButton.hovered ? "#bc303035" : "#98141417"
                                            border.width: 1
                                            border.color: serverHomeButton.visualFocus ? theme.mediaAccent : "#30ffffff"
                                            Behavior on color { ColorAnimation { duration: 120 } }
                                        }

                                        ToolTip.visible: hovered
                                        ToolTip.text: t("action.backToServices")
                                        Accessible.name: t("action.backToServices")
                                    }

                                    Item {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true

                                        MacTitleBarDragArea {
                                            anchors.fill: parent
                                        }

                                        DragHandler {
                                            target: null
                                            acceptedButtons: Qt.LeftButton
                                            enabled: root.usesCustomTitleBar && root.visibility !== Window.FullScreen
                                            onActiveChanged: {
                                                if (active && root.visibility !== Window.FullScreen) {
                                                    windowAppearanceController.startSystemMove()
                                                }
                                            }
                                        }

                                        TapHandler {
                                            acceptedButtons: Qt.LeftButton
                                            enabled: root.usesCustomTitleBar && root.visibility !== Window.FullScreen
                                            exclusiveSignals: TapHandler.DoubleTap
                                            onDoubleTapped: {
                                                windowAppearanceController.performTitleBarDoubleClick()
                                            }
                                        }
                                    }

                                    HeroToolbarButton {
                                        id: homeSearchButton
                                        visible: appViewModel.serverSearchAvailable
                                        searchIcon: true
                                        text: t("search.action")
                                        ToolTip.visible: hovered
                                        ToolTip.text: t("search.action")
                                        Accessible.name: t("search.action")
                                        onClicked: homeSearchPopup.open()
                                    }

                                    HeroToolbarButton {
                                        iconText: "\u21BB"
                                        text: t("action.refresh")
                                        enabled: !appViewModel.loading
                                        ToolTip.visible: hovered
                                        ToolTip.text: t("action.refresh")
                                        Accessible.name: t("action.refresh")
                                        onClicked: appViewModel.refreshHome()
                                    }
                                }

                                Rectangle {
                                    anchors.fill: featuredDots
                                    anchors.margins: -8
                                    radius: height / 2
                                    color: "#750c0d11"
                                    visible: featuredDots.visible && !darkTheme
                                }

                                Row {
                                    id: featuredDots
                                    anchors.right: parent.right
                                    anchors.rightMargin: theme.mediaGutter
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 55
                                    spacing: 8
                                    visible: homePage.featuredCount > 1

                                    Repeater {
                                        model: Math.min(8, homePage.featuredCount)

                                        Rectangle {
                                            readonly property bool selected: !!homeHero.caption && index === homeHero.caption.row
                                            width: selected ? 22 : 6
                                            height: 6
                                            radius: 3
                                            color: selected ? theme.mediaAccent : "#aaffffff"

                                            Behavior on width {
                                                enabled: appViewModel.pageTransitionsEnabled
                                                NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
                                            }
                                            Behavior on color {
                                                enabled: appViewModel.pageTransitionsEnabled
                                                ColorAnimation { duration: 240 }
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                onClicked: {
                                                    homePage.featuredIndex = index
                                                    featuredTimer.restart()
                                                }
                                            }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    anchors.centerIn: parent
                                    visible: homePage.featuredCount === 0 && !homePage.showInitialLoading
                                    spacing: 10

                                    Label {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: appViewModel.currentServerName
                                        color: "#ffffff"
                                        font.pixelSize: 34
                                        font.bold: true
                                    }

                                    Label {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: t("section.noProgress")
                                        color: "#d4d9e0"
                                        font.pixelSize: 15
                                    }
                                }
                            }

                            Column {
                                id: homeSections
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: homeHero.bottom
                                anchors.leftMargin: theme.mediaGutter
                                anchors.rightMargin: theme.mediaGutter
                                topPadding: 4
                                spacing: 24

                                Column {
                                    width: parent.width
                                    spacing: 12

                                    RowLayout {
                                        width: parent.width
                                        height: 34

                                        Label {
                                            Layout.fillWidth: true
                                            text: t("section.continueWatching")
                                            color: theme.text
                                            font.pixelSize: 23
                                            font.bold: true
                                            font.letterSpacing: -0.3
                                        }

                                        Label {
                                            visible: appViewModel.continueItems.count > 0
                                            text: appViewModel.continueItems.count
                                            color: theme.mediaMuted
                                            font.pixelSize: 14
                                        }
                                    }

                                    Item {
                                        id: continueRail
                                        readonly property int columns: Math.max(1, Math.round((width + 16) / 276))
                                        readonly property real cardWidth: (width + 16) / columns - 16
                                        readonly property int cardHeight: Math.round(cardWidth * 9 / 16) + 52
                                        width: parent.width
                                        height: appViewModel.continueItems.count > 0 ? cardHeight + 6 : 36

                                        function maxContentX() {
                                            return Math.max(0, continueList.contentWidth - continueList.width)
                                        }

                                        function scrollBy(delta) {
                                            continueList.contentX = Math.max(0,
                                                Math.min(maxContentX(), continueList.contentX + delta))
                                        }

                                        ListView {
                                            id: continueList
                                            anchors.fill: parent
                                            clip: true
                                            orientation: ListView.Horizontal
                                            boundsBehavior: Flickable.StopAtBounds
                                            spacing: 16
                                            model: appViewModel.continueItems
                                            cacheBuffer: continueRail.cardWidth
                                            reuseItems: true
                                            pixelAligned: true

                                            delegate: ContinueWatchingCard {
                                                id: continueRailCard
                                                width: continueRail.cardWidth
                                                height: continueRail.cardHeight
                                                title: model.name.length > 0 ? model.name : model.seriesName
                                                seriesName: model.itemType === "Episode" ? model.seriesName : ""
                                                seasonEpisode: appViewModel.formatSeasonEpisode(
                                                    model.parentIndexNumber, model.indexNumber)
                                                progressText: appViewModel.formatContinueProgress(model.playedPercentage)
                                                metadata: [model.productionYear, model.runTime].filter(Boolean).join(" · ")
                                                imageUrl: model.imageUrl
                                                backdropUrl: model.backdropImageUrl
                                                progress: model.playedPercentage
                                                onActivated: root.openMediaCardFromCard(
                                                    continueRailCard.posterItem, model.name, "",
                                                    function() { appViewModel.openContinueItem(index) })
                                            }

                                            WheelHandler {
                                                onWheel: function(event) {
                                                    var horizontalDelta = event.angleDelta.x !== 0
                                                        ? -event.angleDelta.x
                                                        : ((event.modifiers & Qt.ShiftModifier)
                                                            ? -event.angleDelta.y : 0)
                                                    if (horizontalDelta !== 0) {
                                                        continueRail.scrollBy(horizontalDelta)
                                                        event.accepted = true
                                                    } else if (event.angleDelta.y !== 0) {
                                                        var maxContentY = Math.max(0,
                                                            homeFlick.contentHeight - homeFlick.height)
                                                        homeFlick.contentY = Math.max(0,
                                                            Math.min(maxContentY,
                                                                homeFlick.contentY - event.angleDelta.y))
                                                        event.accepted = true
                                                    } else {
                                                        event.accepted = false
                                                    }
                                                }
                                            }
                                        }

                                        IconButton {
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.leftMargin: 8
                                            visible: appViewModel.serviceType !== "Emby"
                                                && enabled && appViewModel.continueItems.count > 0
                                            text: "‹"
                                            enabled: continueList.contentX > 1
                                            onClicked: continueRail.scrollBy(-Math.max(320, continueList.width * 0.78))
                                        }

                                        IconButton {
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.rightMargin: 8
                                            visible: appViewModel.serviceType !== "Emby"
                                                && enabled && appViewModel.continueItems.count > 0
                                            text: "›"
                                            enabled: continueList.contentX < continueRail.maxContentX() - 1
                                            onClicked: continueRail.scrollBy(Math.max(320, continueList.width * 0.78))
                                        }

                                        MutedText {
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            visible: appViewModel.continueItems.count === 0 && !homePage.showInitialLoading
                                            color: theme.mediaMuted
                                            text: t("section.noProgress")
                                        }
                                    }
                                }

                                Column {
                                    id: librarySection
                                    width: parent.width
                                    spacing: 12

                                    RowLayout {
                                        width: parent.width
                                        height: 34

                                        Label {
                                            Layout.fillWidth: true
                                            text: t("section.libraries")
                                            color: theme.text
                                            font.pixelSize: 23
                                            font.bold: true
                                        }
                                    }

                                    ListView {
                                        id: libraryGrid
                                        width: parent.width
                                        height: Math.round(continueRail.cardWidth * 9 / 16) + 42
                                        clip: true
                                        orientation: ListView.Horizontal
                                        boundsBehavior: Flickable.StopAtBounds
                                        spacing: 16
                                        model: appViewModel.libraries

                                        delegate: LibraryCard {
                                            width: continueRail.cardWidth
                                            height: libraryGrid.height - 6
                                            name: model.name
                                            imageUrl: model.imageUrl
                                            itemCount: model.childCount
                                            onActivated: appViewModel.openLibrary(index)
                                        }

                                        WheelHandler {
                                            onWheel: function(event) {
                                                var horizontalDelta = event.angleDelta.x !== 0
                                                    ? -event.angleDelta.x
                                                    : ((event.modifiers & Qt.ShiftModifier)
                                                        ? -event.angleDelta.y : 0)
                                                if (horizontalDelta !== 0) {
                                                    libraryGrid.contentX = Math.max(0,
                                                        Math.min(libraryGrid.contentWidth - libraryGrid.width,
                                                            libraryGrid.contentX + horizontalDelta))
                                                    event.accepted = true
                                                } else if (event.angleDelta.y !== 0) {
                                                    var maxContentY = Math.max(0,
                                                        homeFlick.contentHeight - homeFlick.height)
                                                    homeFlick.contentY = Math.max(0,
                                                        Math.min(maxContentY,
                                                            homeFlick.contentY - event.angleDelta.y))
                                                    event.accepted = true
                                                } else {
                                                    event.accepted = false
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                                }
                            }
                        }
                    }

                    Loader {
                        id: traditionalHomeLoader
                        anchors.fill: parent
                        active: appViewModel.loggedIn && !homePage.trendyLayout
                        asynchronous: true
                        onStatusChanged: serviceTransitionOverlay.maybeRelease()
                        sourceComponent: TraditionalMediaHome {}
                    }

                    PageLoadingPanel {
                        anchors.centerIn: parent
                        // Only cover the home page itself; the loaders stay
                        // alive across visits now, so the not-yet-Ready case
                        // only occurs on the very first incubation.
                        visible: homePage.visible
                            && homePage.trendyLayout
                            && (homePage.showInitialLoading
                                || trendyHomeLoader.status !== Loader.Ready)
                        title: t("loading.home")
                        subtitle: t("loading.homeHint")
                    }
                }

                Item {
                    id: libraryPage
                    property bool showInitialLoading: appViewModel.libraryItemsLoading && appViewModel.items.count === 0

                    GridView {
                        id: itemGrid
                        anchors.fill: parent
                        clip: true
                        model: appViewModel.items
                        cellWidth: width / Math.max(1, Math.round(width / 188))
                        cellHeight: Math.round((cellWidth - 16) * 1.5) + 68
                        opacity: libraryPage.showInitialLoading ? 0.24 : 1
                        cacheBuffer: cellHeight
                        reuseItems: true
                        pixelAligned: true

                        Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

                        onMovementEnded: {
                            if (atYEnd && appViewModel.loggedIn && !appViewModel.loading) {
                                appViewModel.loadMoreItems()
                            }
                        }

                        delegate: MediaPoster {
                            width: itemGrid.cellWidth - 16
                            height: itemGrid.cellHeight - 16
                            title: model.name
                            subtitle: model.productionYear.length > 0 ? model.productionYear + " · " + model.itemType : model.itemType
                            imageUrl: model.imageUrl
                            progress: model.playedPercentage
                            onActivated: appViewModel.openItem(index)
                        }
                    }

                    PageLoadingPanel {
                        anchors.centerIn: parent
                        visible: libraryPage.showInitialLoading
                        title: t("loading.library")
                        subtitle: t("loading.libraryHint")
                    }
                }

                Item {
                    id: serverSearchPage
                    property bool showInitialLoading: appViewModel.serverSearchLoading
                        && appViewModel.serverSearchResults.count === 0

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 14

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: t("search.results")
                                    color: theme.text
                                    font.pixelSize: 22
                                    font.bold: true
                                    elide: Text.ElideRight
                                }

                                MutedText {
                                    Layout.fillWidth: true
                                    text: t("search.resultsFor") + " “" + appViewModel.activeServerSearchTerm + "”"
                                    elide: Text.ElideRight
                                }
                            }

                            Rectangle {
                                Layout.preferredWidth: searchResultCount.implicitWidth + 20
                                Layout.preferredHeight: 28
                                radius: 8
                                color: root.withAlpha(theme.primary, darkTheme ? 0.18 : 0.10)
                                border.color: root.withAlpha(theme.primary, 0.42)

                                Label {
                                    id: searchResultCount
                                    anchors.centerIn: parent
                                    text: t("search.resultCount").arg(appViewModel.serverSearchResults.count)
                                    color: theme.primary
                                    font.pixelSize: 12
                                    font.bold: true
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            GridView {
                                id: serverSearchGrid
                                anchors.fill: parent
                                clip: true
                                model: appViewModel.serverSearchResults
                                cellWidth: width / Math.max(1, Math.round(width / 188))
                                cellHeight: Math.round((cellWidth - 16) * 1.5) + 68
                                opacity: serverSearchPage.showInitialLoading ? 0.24 : 1
                                cacheBuffer: cellHeight
                                reuseItems: true
                                pixelAligned: true

                                Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

                                onMovementEnded: {
                                    if (atYEnd && appViewModel.serverSearchHasMore && !appViewModel.serverSearchLoading) {
                                        appViewModel.loadMoreServerSearchResults()
                                    }
                                }

                                delegate: MediaPoster {
                                    width: serverSearchGrid.cellWidth - 16
                                    height: serverSearchGrid.cellHeight - 16
                                    title: model.name
                                    subtitle: model.itemType === "Episode" && model.seriesName.length > 0
                                        ? model.seriesName + (appViewModel.formatSeasonEpisode(model.parentIndexNumber, model.indexNumber).length > 0
                                            ? " · " + appViewModel.formatSeasonEpisode(model.parentIndexNumber, model.indexNumber) : "")
                                        : model.productionYear.length > 0 ? model.productionYear + " · " + model.itemType : model.itemType
                                    imageUrl: model.imageUrl
                                    progress: model.playedPercentage
                                    onActivated: appViewModel.openServerSearchItem(index)
                                }
                            }

                            ColumnLayout {
                                anchors.centerIn: parent
                                visible: !appViewModel.serverSearchLoading
                                    && appViewModel.serverSearchResults.count === 0
                                spacing: 9

                                Rectangle {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 54
                                    Layout.preferredHeight: 54
                                    radius: 8
                                    color: root.withAlpha(theme.primary, darkTheme ? 0.20 : 0.12)
                                    border.color: root.withAlpha(theme.primary, 0.42)

                                    SearchGlyph {
                                        anchors.centerIn: parent
                                        iconColor: theme.primary
                                        scale: 1.4
                                    }
                                }

                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: t("search.noResults")
                                    color: theme.text
                                    font.pixelSize: 18
                                    font.bold: true
                                }

                                MutedText {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: t("search.noResultsHint")
                                }
                            }

                            PageLoadingPanel {
                                anchors.centerIn: parent
                                visible: serverSearchPage.showInitialLoading
                                title: t("search.loading")
                                subtitle: t("search.loadingHint")
                            }
                        }

                        RowLayout {
                            visible: appViewModel.serverSearchLoading
                                && appViewModel.serverSearchResults.count > 0
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredHeight: visible ? 30 : 0
                            spacing: 8

                            LoadingSpinner {
                                running: parent.visible
                                implicitWidth: 24
                                implicitHeight: 24
                            }

                            MutedText {
                                text: t("search.loading")
                            }
                        }
                    }
                }

                DetailPage {}

                PlayerPage {
                    id: playerPageInstance
                    audioPalette: playbackPalette
                }

                IptvPage {}

                WebDavPage {
                    theme: root.theme
                    darkTheme: root.darkTheme
                    vm: appViewModel
                    accentColor: root.serviceAccentColor("WebDAV")
                    tFunc: function(key) { return root.t(key) }
                    formatBytesFunc: function(bytes) { return root.formatBytes(bytes) }
                    formatTimeFunc: function(sec) { return root.formatPlaybackTime(sec) }
                    withAlphaFunc: function(c, a) { return root.withAlpha(c, a) }
                    onOpenNewFolderDialog: webDavNewFolderDialog.open()
                }

                TransfersPage {}

                HistoryPage {}

                ScheduledTasksPage {}

                LocalMediaPage {}

                LinkPlaybackPage {}

                GlobalHistoryPage {}

                M3u8sManagerPage {}

                SettingsPage {}

                EncryptedHlsRestorePage {}

                Loader {
                    active: appViewModel.navidrome.active
                    sourceComponent: NavidromePage {}
                }
            }
        }

        // The hidden StackLayout page cannot sample a newly loaded sleeve. Use
        // the visible cover and keep the same palette across minimize/restore.
        PosterPalette {
            id: playbackPalette
            visible: appViewModel.webDavAudioPlaybackActive
            transitionMs: 680
            artwork: !visible ? null : webDavAudioMiniPlayer.visible && !audioMotion.moving
                ? webDavAudioMiniPlayer.coverSample : playerPageInstance.coverSample
        }

        // The mini player is a floating overlay (z: 200, imperative x/y placement):
        // it must NOT be a ColumnLayout child, or the bar would reserve a 94px row
        // below the page stack once minimized, shaving that height off every page —
        // the WebDAV audio list then ended early with a blank band beneath it.
        WebDavAudioMiniPlayer {
            id: webDavAudioMiniPlayer
            playerPage: playerPageInstance
            visible: appViewModel.webDavAudioPlaybackActive && audioMotion.view !== "player"
            opacity: audioMotion.moving ? 1 - audioMotion.phase(0, 0.14) : 1
            z: 200
        }
    }

    DropArea {
        id: localVideoDropArea
        anchors.fill: parent
        z: 10000
        enabled: root.dragFromRow < 0

        onEntered: function(drag) {
            drag.accepted = drag.hasUrls && drag.urls.length > 0
        }

        onDropped: function(drop) {
            if (!drop.hasUrls || drop.urls.length === 0) {
                drop.accepted = false
                return
            }
            if (appViewModel.openDroppedLocalVideo(drop.urls[0], playerPageInstance.playbackPosition)) {
                drop.acceptProposedAction()
            } else {
                drop.accepted = false
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: localVideoDropArea.containsDrag
            color: root.withAlpha(theme.bg, 0.9)
            border.color: theme.primary
            border.width: 3

            Column {
                anchors.centerIn: parent
                spacing: 10

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: t("local.dropVideo")
                    color: theme.text
                    font.pixelSize: 30
                    font.bold: true
                }

                MutedText {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: t("local.dropVideoHint")
                    font.pixelSize: 16
                }
            }
        }
    }

    component ModernDialog: Dialog {
        id: modernDialog
        property bool destructive: false
        modal: true
        anchors.centerIn: parent
        padding: 22
        topPadding: modernDialog.title.length > 0 ? 6 : 22
        background: Rectangle {
            color: theme.surface
            radius: 16
            border.width: 1
            border.color: root.withAlpha(theme.text, darkTheme ? 0.08 : 0.06)
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowBlur: 1.0
                shadowOpacity: darkTheme ? 0.55 : 0.18
                shadowVerticalOffset: 14
                shadowColor: "#000000"
            }
        }
        header: Item {
            visible: modernDialog.title.length > 0
            implicitHeight: modernDialog.title.length > 0 ? 58 : 0

            Label {
                anchors.fill: parent
                anchors.leftMargin: 22
                anchors.rightMargin: 22
                anchors.topMargin: 6
                text: modernDialog.title
                color: theme.text
                font.pixelSize: 18
                font.bold: true
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
        footer: DialogButtonBox {
            visible: modernDialog.standardButtons !== Dialog.NoButton
            standardButtons: modernDialog.standardButtons
            alignment: Qt.AlignRight
            spacing: 10
            padding: 18
            topPadding: 4
            background: Item {}
            delegate: DialogAction {
                danger: modernDialog.destructive && affirmative
            }
        }
        contentItem: ColumnLayout {
            spacing: 14
        }
    }

    component ModernButton: Button {
        id: modernButton
        property bool danger: false
        property bool accent: false
        property string caption: text
        implicitHeight: theme.controlHeight
        leftPadding: 16
        rightPadding: 16
        font.pixelSize: 13
        font.weight: Font.DemiBold
        hoverEnabled: true
        scale: down ? 0.975 : 1
        Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }
        contentItem: Label {
            text: modernButton.caption
            color: !modernButton.enabled ? theme.muted
                : modernButton.danger ? theme.destructiveText
                : modernButton.accent ? theme.mediaInk : theme.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            font: modernButton.font
        }
        background: Rectangle {
            radius: theme.controlRadius
            color: !modernButton.enabled ? root.withAlpha(theme.text, 0.06)
                : modernButton.danger ? root.withAlpha(theme.danger, modernButton.down ? 0.22 : modernButton.hovered ? 0.16 : 0.09)
                : modernButton.accent ? (modernButton.down ? theme.actionPressed : modernButton.hovered ? theme.actionHover : theme.mediaAccent)
                : modernButton.down ? theme.controlPressed : modernButton.hovered ? theme.controlHover : theme.controlFill
            border.width: modernButton.visualFocus ? 2 : 1
            border.color: !modernButton.enabled ? "transparent"
                : modernButton.visualFocus ? (modernButton.accent ? theme.mediaInk : theme.mediaFocus)
                : modernButton.danger ? root.withAlpha(theme.danger, modernButton.hovered ? 0.55 : 0.24)
                : modernButton.accent ? root.withAlpha(theme.mediaInk, 0.1)
                : modernButton.hovered ? theme.hoverEdge : theme.controlEdge
            Behavior on color { ColorAnimation { duration: 110 } }
        }
    }

    // Qt supplies the standard button text in the OS language. Use the app
    // language for the caption while Qt keeps ownership of the button role.
    component DialogAction: ModernButton {
        property string acceptCaption: t("action.ok")
        readonly property bool affirmative: DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole
        accent: affirmative && !danger
        caption: danger ? t("action.delete") : affirmative ? acceptCaption : DialogButtonBox.buttonRole === DialogButtonBox.RejectRole
            ? t("action.cancel") : text
        Accessible.name: caption
        implicitWidth: Math.max(86, implicitContentWidth + leftPadding + rightPadding)
    }

    component IconButton: ModernButton {
        implicitWidth: 38
        leftPadding: 0
        rightPadding: 0
    }

    component MonochromeIcon: Item {
        id: monochromeIcon
        property url source
        property color iconColor: theme.text

        Image {
            id: monochromeIconSource
            anchors.fill: parent
            source: monochromeIcon.source
            sourceSize.width: Math.max(1, Math.round(width * 2))
            sourceSize.height: Math.max(1, Math.round(height * 2))
            fillMode: Image.PreserveAspectFit
            visible: false
        }

        MultiEffect {
            anchors.fill: parent
            source: monochromeIconSource
            autoPaddingEnabled: false
            colorization: 1
            colorizationColor: monochromeIcon.iconColor
        }
    }

    component ToolbarGlyphButton: Button {
        id: toolbarGlyphButton
        property url glyphSource
        property string description: ""
        property bool selected: false
        property real glyphSize: 18
        // Hover plate geometry shared with WindowControlButton: one inset squircle per 38px cell keeps
        // the page actions and the caption buttons in the same visual family.
        readonly property real platePadding: 4
        readonly property real plateRadius: 10
        // Icon-only actions on the service page stay tooltip-free (their plates plus Accessible.name are
        // the documented contract); the home view keeps its historical hover hint through this opt-in.
        property bool tooltipVisible: false

        implicitWidth: root.usesMacUnifiedTitleBar ? 34 : 38
        implicitHeight: root.usesMacUnifiedTitleBar ? 34 : 38
        padding: (implicitHeight - glyphSize) / 2
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        opacity: enabled ? 1 : 0.45
        scale: down ? 0.96 : 1
        Accessible.name: description
        ToolTip.visible: tooltipVisible && hovered
        ToolTip.text: description

        contentItem: MonochromeIcon {
            source: toolbarGlyphButton.glyphSource
            // Resting muted, lit on hover, accent when the tool is engaged - the same ramp the caption
            // buttons use, instead of inverting the glyph into a filled block.
            iconColor: toolbarGlyphButton.selected ? theme.mediaFocus
                : toolbarGlyphButton.hovered || toolbarGlyphButton.activeFocus ? theme.text : theme.muted

            Behavior on iconColor { ColorAnimation { duration: 110 } }
        }

        background: Item {
            Rectangle {
                anchors.centerIn: parent
                width: toolbarGlyphButton.width - 2 * toolbarGlyphButton.platePadding
                height: toolbarGlyphButton.height - 2 * toolbarGlyphButton.platePadding
                radius: toolbarGlyphButton.plateRadius
                color: toolbarGlyphButton.selected
                    ? theme.selectionTint
                    : root.withAlpha(theme.text, toolbarGlyphButton.down
                        ? (darkTheme ? 0.18 : 0.12) : (darkTheme ? 0.10 : 0.06))
                opacity: toolbarGlyphButton.selected || toolbarGlyphButton.down
                    || toolbarGlyphButton.hovered || toolbarGlyphButton.activeFocus ? 1 : 0
                border.width: toolbarGlyphButton.visualFocus ? 2 : 0
                border.color: theme.mediaFocus

                Behavior on opacity { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: 110 } }
            }
        }

        Behavior on scale {
            NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
        }
    }

    component ServiceToolMenuItem: Button {
        id: serviceToolMenuItem
        property url glyphSource

        implicitWidth: 214
        implicitHeight: 46
        leftPadding: 11
        rightPadding: 11
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        Accessible.name: text

        contentItem: RowLayout {
            spacing: 11

            Rectangle {
                Layout.preferredWidth: 30
                Layout.preferredHeight: 30
                radius: 6
                color: serviceToolMenuItem.down
                    ? root.withAlpha(theme.text, darkTheme ? 0.20 : 0.10)
                    : serviceToolMenuItem.hovered || serviceToolMenuItem.activeFocus
                        ? root.withAlpha(theme.text, darkTheme ? 0.10 : 0.055)
                        : root.withAlpha(theme.text, darkTheme ? 0.07 : 0.035)

                MonochromeIcon {
                    anchors.centerIn: parent
                    width: 18
                    height: 18
                    source: serviceToolMenuItem.glyphSource
                    iconColor: theme.text
                }
            }

            Label {
                Layout.fillWidth: true
                text: serviceToolMenuItem.text
                color: theme.text
                font.pixelSize: 13
                font.bold: true
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: 6
            color: serviceToolMenuItem.down
                ? root.withAlpha(theme.text, darkTheme ? 0.15 : 0.08)
                : serviceToolMenuItem.hovered || serviceToolMenuItem.activeFocus
                    ? theme.elevatedHover : "transparent"
            border.width: serviceToolMenuItem.activeFocus ? 1 : 0
            border.color: theme.primary

            Behavior on color {
                ColorAnimation { duration: 100 }
            }
        }
    }

    component SearchGlyph: Item {
        property color iconColor: "#ffffff"
        implicitWidth: 18
        implicitHeight: 18

        Rectangle {
            width: 14
            height: 14
            radius: 7
            color: "transparent"
            border.width: 2
            border.color: parent.iconColor
        }
        Rectangle {
            x: 11
            y: 10
            width: 8
            height: 2
            radius: 1
            color: parent.iconColor
            transformOrigin: Item.Left
            rotation: 45
            antialiasing: true
        }
    }

    component PosterPalette: Item {
        id: palette
        required property Item artwork
        property var tones: []
        property int transitionMs: 480
        readonly property int duration: appViewModel.pageTransitionsEnabled ? transitionMs : 0
        signal sampleReady()
        property color leftTint: posterTint(0)
        property color centerTint: posterTint(1)
        property color rightTint: posterTint(2)
        function posterTint(index) {
            if (!tones.length)
                return theme.bg
            const tone = tones[index]
            if (darkTheme)
                return tone
            // Keep the hue visible on a bright surface, even for dark artwork.
            const saturation = Math.min(0.86, tone.hsvSaturation * 1.35)
            return Qt.hsla(Math.max(0, tone.hsvHue), saturation, 0.73, 1)
        }

        Behavior on leftTint { ColorAnimation { duration: palette.duration; easing.type: Easing.InOutCubic } }
        Behavior on centerTint { ColorAnimation { duration: palette.duration; easing.type: Easing.InOutCubic } }
        Behavior on rightTint { ColorAnimation { duration: palette.duration; easing.type: Easing.InOutCubic } }

        function applySample(colors) {
            tones = colors
            sampleReady()
        }

        // A different poster may have been requested while the grab was in flight.
        function sample() {
            const image = artwork
            if (!image || image.status === Image.Error || image.status === Image.Null) {
                applySample([])
                return
            }
            if (!visible || image.status !== Image.Ready || !image.width || !image.height)
                return

            const url = image.source
            if (!image.grabToImage(function(result) {
                if (image && image === palette.artwork && image.source === url && image.status === Image.Ready)
                    palette.applySample(appViewModel.featuredColors(result.image))
            }, Qt.size(96, 48))) {
                applySample([])
            }
        }

        onArtworkChanged: Qt.callLater(sample)
        onVisibleChanged: if (visible) Qt.callLater(sample)
        Connections {
            target: palette.artwork
            function onStatusChanged() { Qt.callLater(palette.sample) }
            function onSourceChanged() { Qt.callLater(palette.sample) }
        }
    }

    component AudioBackdrop: Item {
        id: wash
        required property color leftTint
        required property color centerTint
        required property color rightTint
        // A small interpolated texture keeps the wash independent of window
        // resolution and only repaints while the palette is changing.
        Canvas {
            width: 160
            height: 100
            smooth: true
            transform: Scale { xScale: wash.width / 160; yScale: wash.height / 100 }
            readonly property color leftTone: wash.leftTint
            readonly property color midTone: wash.centerTint
            readonly property color rightTone: wash.rightTint
            readonly property color base: theme.bg
            onLeftToneChanged: requestPaint()
            onMidToneChanged: requestPaint()
            onRightToneChanged: requestPaint()
            onBaseChanged: requestPaint()
            onVisibleChanged: if (visible) requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.fillStyle = base
                c.fillRect(0, 0, width, height)
                function glow(x, y, radius, tone, strength) {
                    const g = c.createRadialGradient(x, y, 0, x, y, radius)
                    g.addColorStop(0, root.withAlpha(tone, strength))
                    g.addColorStop(0.48, root.withAlpha(tone, strength * 0.63))
                    g.addColorStop(1, root.withAlpha(tone, 0))
                    c.fillStyle = g
                    c.fillRect(0, 0, width, height)
                }
                glow(4, 6, 116, leftTone, darkTheme ? 0.46 : 0.74)
                glow(88, 2, 95, midTone, darkTheme ? 0.40 : 0.58)
                glow(157, 62, 113, rightTone, darkTheme ? 0.32 : 0.60)
                glow(44, 110, 84, midTone, darkTheme ? 0.13 : 0.24)
            }
        }
    }

    component PosterAtmosphere: PosterPalette {
        id: wash
        required property real heroHeight
        readonly property color shadowTint: Qt.tint("#0c0d11", root.withAlpha(leftTint, 0.13))
        // Reserve contrast for the synopsis above the action button.
        readonly property real textFadeHeight: 134
        readonly property real fadeHeight: softwareFade ? Math.min(textFadeHeight, heroHeight * 0.46) : heroHeight * 0.46
        readonly property bool softwareFade: GraphicsInfo.api === GraphicsInfo.Software
        readonly property color edgeOverlay: softwareFade
            ? Qt.tint(theme.bg, root.withAlpha(centerTint, darkTheme ? 0.32 : 0.82))
            : root.withAlpha(theme.bg, darkTheme ? 0.68 : 0.18)
        readonly property Component fadeComponent: softwareFade ? gradientFade : shaderFade

        Component {
            id: shaderFade
            ShaderEffect {
                property real textFadeStart: Math.max(0, 1 - wash.textFadeHeight / Math.max(1, height))
                property color leftTint: wash.leftTint
                property color centerTint: wash.centerTint
                property color rightTint: wash.rightTint
                property color edgeOverlay: wash.edgeOverlay
                fragmentShader: "qrc:/app/shaders/poster-fade.frag.qsb"
            }
        }

        Component {
            id: gradientFade
            Rectangle {
                gradient: Gradient {
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 0.2; color: root.withAlpha(wash.edgeOverlay, 0.10) }
                    GradientStop { position: 0.5; color: root.withAlpha(wash.edgeOverlay, 0.50) }
                    GradientStop { position: 0.8; color: root.withAlpha(wash.edgeOverlay, 0.90) }
                    GradientStop { position: 1; color: wash.edgeOverlay }
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: wash.leftTint }
                GradientStop { position: 0.5; color: wash.centerTint }
                GradientStop { position: 1; color: wash.rightTint }
            }
        }
        Rectangle {
            width: parent.width
            height: wash.heroHeight
            color: "#be0c0d11"
        }
        Rectangle {
            y: wash.heroHeight
            width: parent.width
            height: Math.max(0, parent.height - y)
            gradient: Gradient {
                GradientStop { position: 0; color: wash.edgeOverlay }
                GradientStop { position: 0.22; color: root.withAlpha(theme.bg, darkTheme ? 0.66 : 0.24) }
                GradientStop { position: 0.62; color: root.withAlpha(theme.bg, darkTheme ? 0.81 : 0.54) }
                GradientStop { position: 1; color: theme.bg }
            }
        }
    }

    component HeroToolbarButton: Button {
        id: heroToolbarButton
        property string iconText: ""
        property bool searchIcon: false

        implicitHeight: 46
        leftPadding: 14
        rightPadding: 16
        hoverEnabled: true
        opacity: enabled ? 1 : 0.55

        contentItem: RowLayout {
            spacing: 8

            SearchGlyph {
                visible: heroToolbarButton.searchIcon
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                visible: !heroToolbarButton.searchIcon
                text: heroToolbarButton.iconText
                color: "#ffffff"
                font.pixelSize: 16
                font.bold: true
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                text: heroToolbarButton.text
                color: "#ffffff"
                font.pixelSize: 14
                font.bold: true
                elide: Text.ElideRight
                Layout.alignment: Qt.AlignVCenter
            }
        }

        scale: down ? 0.97 : 1
        Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }

        background: Rectangle {
            radius: height / 2
            color: heroToolbarButton.down ? "#dc141417"
                : heroToolbarButton.hovered ? "#bc303035" : "#98141417"
            border.width: heroToolbarButton.visualFocus ? 2 : 1
            border.color: heroToolbarButton.visualFocus ? "white" : "#30ffffff"
            Behavior on color { ColorAnimation { duration: 120 } }
        }
    }

    component MediaActionButton: Button {
        id: mediaAction
        implicitHeight: 46
        leftPadding: 24
        rightPadding: 24
        hoverEnabled: true
        font.pixelSize: 16
        font.bold: true
        opacity: enabled ? 1 : 0.6
        scale: down ? 0.98 : hovered ? 1.02 : 1
        Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

        contentItem: Label {
            text: mediaAction.text
            color: theme.mediaInk
            font: mediaAction.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: 12
            border.width: mediaAction.visualFocus ? 2 : 0
            border.color: theme.mediaInk
            color: mediaAction.down ? theme.actionPressed : mediaAction.hovered ? theme.actionHover : theme.mediaAccent
            Behavior on color { ColorAnimation { duration: 110 } }
        }
    }

    component AudioControlIcon: Canvas {
        property string kind: "play"
        property color iconColor: theme.text
        antialiasing: true

        onKindChanged: requestPaint()
        onIconColorChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            var w = width
            var h = height
            ctx.clearRect(0, 0, w, h)
            ctx.fillStyle = iconColor
            ctx.strokeStyle = iconColor
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            if (kind === "play") {
                ctx.beginPath()
                ctx.moveTo(w * 0.38, h * 0.27)
                ctx.lineTo(w * 0.72, h * 0.50)
                ctx.lineTo(w * 0.38, h * 0.73)
                ctx.closePath()
                ctx.fill()
                return
            }
            if (kind === "pause") {
                ctx.fillRect(w * 0.31, h * 0.27, w * 0.13, h * 0.46)
                ctx.fillRect(w * 0.56, h * 0.27, w * 0.13, h * 0.46)
                return
            }
            if (kind === "previous" || kind === "next") {
                var previous = kind === "previous"
                ctx.fillRect(previous ? w * 0.25 : w * 0.67, h * 0.29, w * 0.09, h * 0.42)
                ctx.beginPath()
                if (previous) {
                    ctx.moveTo(w * 0.67, h * 0.27)
                    ctx.lineTo(w * 0.36, h * 0.50)
                    ctx.lineTo(w * 0.67, h * 0.73)
                } else {
                    ctx.moveTo(w * 0.33, h * 0.27)
                    ctx.lineTo(w * 0.64, h * 0.50)
                    ctx.lineTo(w * 0.33, h * 0.73)
                }
                ctx.closePath()
                ctx.fill()
                return
            }

            ctx.lineWidth = Math.max(1.7, Math.min(w, h) * 0.075)
            if (kind === "quiet" || kind === "loud") {
                ctx.beginPath()
                ctx.moveTo(w * 0.10, h * 0.37)
                ctx.lineTo(w * 0.27, h * 0.37)
                ctx.lineTo(w * 0.49, h * 0.18)
                ctx.lineTo(w * 0.49, h * 0.82)
                ctx.lineTo(w * 0.27, h * 0.63)
                ctx.lineTo(w * 0.10, h * 0.63)
                ctx.closePath()
                ctx.fill()
                if (kind === "loud") {
                    for (let r of [0.24, 0.41]) {
                        ctx.beginPath()
                        ctx.arc(w * 0.48, h * 0.50, w * r, -0.78, 0.78)
                        ctx.stroke()
                    }
                }
                return
            }
            if (kind === "rewind15" || kind === "forward15") {
                ctx.save()
                ctx.translate(w / 2, h / 2)
                if (kind === "forward15") ctx.scale(-1, 1)
                ctx.beginPath()
                ctx.arc(0, 0, w * 0.38, -Math.PI / 2, -Math.PI * 2.3, true)
                ctx.moveTo(w * 0.11, -h * 0.49)
                ctx.lineTo(0, -h * 0.38)
                ctx.lineTo(w * 0.11, -h * 0.27)
                ctx.stroke()
                ctx.restore()
                ctx.font = "600 " + Math.round(h * 0.38) + "px sans-serif"
                ctx.textAlign = "center"
                ctx.textBaseline = "middle"
                ctx.fillText("15", w / 2, h * 0.53)
                return
            }
            if (kind === "pip" || kind === "restore") {
                ctx.beginPath()
                ctx.roundedRect(w * 0.08, h * 0.17, w * 0.84, h * 0.66, 2, 2)
                ctx.stroke()
                if (kind === "pip") {
                    ctx.fillRect(w * 0.49, h * 0.46, w * 0.32, h * 0.26)
                } else {
                    ctx.beginPath()
                    ctx.moveTo(w * 0.66, h * 0.64)
                    ctx.lineTo(w * 0.34, h * 0.36)
                    ctx.lineTo(w * 0.57, h * 0.36)
                    ctx.moveTo(w * 0.34, h * 0.36)
                    ctx.lineTo(w * 0.34, h * 0.57)
                    ctx.stroke()
                }
                return
            }
            if (kind === "close") {
                ctx.beginPath()
                ctx.moveTo(w * 0.23, h * 0.23)
                ctx.lineTo(w * 0.77, h * 0.77)
                ctx.moveTo(w * 0.23, h * 0.77)
                ctx.lineTo(w * 0.77, h * 0.23)
                ctx.stroke()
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
                if (kind === "pinned") ctx.fill()
                ctx.moveTo(w * 0.5, h * 0.62)
                ctx.lineTo(w * 0.5, h * 0.89)
                ctx.stroke()
                return
            }
            if (kind === "order") {
                ctx.beginPath()
                ctx.moveTo(w * 0.22, h * 0.50)
                ctx.lineTo(w * 0.72, h * 0.50)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(w * 0.60, h * 0.34)
                ctx.lineTo(w * 0.74, h * 0.50)
                ctx.lineTo(w * 0.60, h * 0.66)
                ctx.stroke()
                return
            }

            ctx.beginPath()
            ctx.moveTo(w * 0.24, h * 0.34)
            ctx.lineTo(w * 0.72, h * 0.34)
            ctx.lineTo(w * 0.62, h * 0.23)
            ctx.moveTo(w * 0.72, h * 0.34)
            ctx.lineTo(w * 0.62, h * 0.45)
            ctx.moveTo(w * 0.76, h * 0.66)
            ctx.lineTo(w * 0.28, h * 0.66)
            ctx.lineTo(w * 0.38, h * 0.55)
            ctx.moveTo(w * 0.28, h * 0.66)
            ctx.lineTo(w * 0.38, h * 0.77)
            ctx.stroke()
            if (kind === "repeatOne") {
                ctx.font = "600 " + Math.round(h * 0.30) + "px sans-serif"
                ctx.textAlign = "center"
                ctx.textBaseline = "middle"
                ctx.fillText("1", w * 0.50, h * 0.51)
            }
        }
    }

    component AudioTransportButton: Button {
        id: transportButton
        property bool artworkStyle: false
        readonly property color foreground: primaryAction ? (artworkStyle ? theme.bg : "#ffffff") : theme.text
        property string iconKind: "play"
        property bool primaryAction: false
        property bool loading: false
        implicitWidth: artworkStyle ? (primaryAction ? 62 : 50) : (primaryAction ? 54 : 44)
        implicitHeight: implicitWidth
        padding: 0
        hoverEnabled: true
        scale: down ? 0.94 : hovered && artworkStyle ? 1.05 : 1
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

        contentItem: Item {
            AudioControlIcon {
                anchors.fill: parent
                visible: !transportButton.loading
                kind: transportButton.iconKind
                iconColor: transportButton.enabled ? transportButton.foreground : root.withAlpha(theme.text, 0.32)
            }

            ThumbnailLoadingIcon {
                anchors.centerIn: parent
                running: transportButton.loading
                iconSize: Math.round(Math.min(parent.width, parent.height) * 0.66)
                accentColor: transportButton.foreground
                backgroundVisible: false
            }
        }
        background: Rectangle {
            radius: width / 2
            color: transportButton.artworkStyle
                ? (transportButton.primaryAction ? theme.text
                    : root.withAlpha(theme.text, transportButton.hovered ? 0.10 : 0))
                : transportButton.primaryAction
                ? (transportButton.hovered ? theme.primaryHover : theme.primary)
                : transportButton.down ? root.withAlpha(theme.primary, 0.18)
                : transportButton.hovered ? theme.elevatedHover : theme.elevated
            border.width: transportButton.visualFocus ? 2 : transportButton.artworkStyle ? 0 : 1
            border.color: transportButton.primaryAction
                ? theme.primary
                : transportButton.activeFocus || transportButton.hovered
                    ? root.withAlpha(theme.primary, 0.72) : theme.border
        }
    }

    component PlayerTransportButton: Button {
        id: playerTransportButton
        property string iconKind: "play"
        property string badgeText: ""
        property bool primaryAction: false

        implicitWidth: primaryAction ? 44 : 38
        implicitHeight: primaryAction ? 44 : 38
        padding: 0
        hoverEnabled: true
        opacity: enabled ? 1 : 0.42
        scale: down ? 0.92 : (hovered && primaryAction ? 1.04 : 1)

        Behavior on scale {
            NumberAnimation { duration: 110; easing.type: Easing.OutCubic }
        }

        contentItem: Item {
            PlayerVectorIcon {
                anchors.centerIn: parent
                width: playerTransportButton.primaryAction ? 24 : 26
                height: width
                kind: playerTransportButton.iconKind
                iconColor: playerTransportButton.primaryAction ? "#111114" : "#f5f5f7"
            }

            Label {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 1
                anchors.bottomMargin: 1
                visible: playerTransportButton.badgeText.length > 0
                text: playerTransportButton.badgeText
                color: "#d9ffffff"
                font.pixelSize: 8
                font.bold: true
            }
        }

        background: Rectangle {
            radius: width / 2
            color: playerTransportButton.primaryAction
                ? (playerTransportButton.down ? "#d4d4da"
                    : playerTransportButton.hovered ? "#ffffff" : "#f2f2f7")
                : playerTransportButton.down ? "#3dffffff"
                : playerTransportButton.hovered ? "#24ffffff" : "transparent"
            border.width: playerTransportButton.visualFocus ? 2 : 0
            border.color: "#b3ffffff"
            Behavior on color { ColorAnimation { duration: 120 } }
        }
    }

    component PlayerChromeButton: Button {
        id: playerChromeButton
        property string iconKind: ""
        property string iconText: ""
        property bool danger: false
        property bool compact: false
        property bool iconOnly: false
        property bool active: false
        property bool filledIcon: false
        property bool glassRest: false
        property bool flatRest: false

        readonly property bool isSquareIcon: compact || iconOnly
        readonly property bool hasLeadingIcon: iconKind.length > 0 || iconText.length > 0
        implicitWidth: isSquareIcon
            ? (compact ? 32 : 36)
            : Math.max(46, chromeButtonContent.implicitWidth + 22)
        implicitHeight: compact ? 30 : 34
        leftPadding: isSquareIcon ? 0 : 11
        rightPadding: isSquareIcon ? 0 : 11
        hoverEnabled: true
        opacity: enabled ? 1 : 0.38
        scale: down ? 0.94 : 1

        Behavior on scale {
            NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
        }

        contentItem: RowLayout {
            id: chromeButtonContent
            spacing: playerChromeButton.isSquareIcon || !playerChromeButton.hasLeadingIcon ? 0 : 6

            Item {
                visible: playerChromeButton.hasLeadingIcon
                Layout.preferredWidth: playerChromeButton.compact ? 17 : 19
                Layout.preferredHeight: playerChromeButton.compact ? 17 : 19
                Layout.fillWidth: playerChromeButton.isSquareIcon
                Layout.alignment: Qt.AlignVCenter

                PlayerVectorIcon {
                    anchors.centerIn: parent
                    width: playerChromeButton.compact ? 16 : 18
                    height: width
                    visible: playerChromeButton.iconKind.length > 0
                    kind: playerChromeButton.iconKind
                    filled: playerChromeButton.filledIcon
                    iconColor: playerChromeButton.iconKind === "pinned" ? theme.mediaAccent
                        : playerChromeButton.danger ? "#ffd9d6"
                        : playerChromeButton.active ? "#ffffff" : "#ebffffff"
                }

                Label {
                    anchors.centerIn: parent
                    visible: playerChromeButton.iconKind.length === 0 && playerChromeButton.iconText.length > 0
                    text: playerChromeButton.iconText
                    color: playerChromeButton.danger ? "#ffd9d6" : "#f5f5f7"
                    font.pixelSize: playerChromeButton.iconText.length > 3 ? 10 : 12
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            Label {
                visible: !playerChromeButton.isSquareIcon && playerChromeButton.text.length > 0
                Layout.fillWidth: !playerChromeButton.hasLeadingIcon
                text: playerChromeButton.text
                color: playerChromeButton.danger ? "#ffe5e3"
                    : playerChromeButton.active ? "#ffffff" : "#ebffffff"
                font.pixelSize: 12
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                horizontalAlignment: playerChromeButton.hasLeadingIcon ? Text.AlignLeft : Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: height / 2
            color: playerChromeButton.danger
                ? playerChromeButton.down ? "#b3ff453a"
                    : playerChromeButton.hovered ? "#8cff453a" : "#52ff453a"
                : playerChromeButton.active
                    ? (playerChromeButton.down ? "#47ffffff" : "#30ffffff")
                : playerChromeButton.down ? "#3dffffff"
                    : playerChromeButton.hovered ? "#22ffffff"
                    : (playerChromeButton.glassRest || (!playerChromeButton.iconOnly && !playerChromeButton.flatRest)) ? "#16ffffff" : "transparent"
            border.width: playerChromeButton.visualFocus ? 2 : (playerChromeButton.active ? 1 : 0)
            border.color: playerChromeButton.visualFocus ? "#b3ffffff" : "#2effffff"
            Behavior on color { ColorAnimation { duration: 120 } }
        }
    }

    component AudioRepeatButton: Button {
        id: repeatButton
        property string iconKind: "order"
        property bool selected: false
        implicitWidth: 34
        implicitHeight: 32
        padding: 0

        contentItem: AudioControlIcon {
            kind: repeatButton.iconKind
            iconColor: repeatButton.selected ? theme.bg : root.withAlpha(theme.text, 0.72)
        }
        background: Rectangle {
            radius: 8
            color: repeatButton.selected
                ? theme.text
                : repeatButton.hovered ? theme.elevatedHover : "transparent"
            border.width: repeatButton.activeFocus ? 2 : 1
            border.color: repeatButton.visualFocus ? theme.mediaFocus : "transparent"
        }
    }

    component AudioRepeatModeSwitch: Rectangle {
        implicitWidth: 112
        implicitHeight: 38
        radius: 11
        color: root.withAlpha(theme.text, 0.07)

        RowLayout {
            anchors.fill: parent
            anchors.margins: 3
            spacing: 2

            AudioRepeatButton {
                Layout.fillWidth: true
                Layout.fillHeight: true
                iconKind: "order"
                selected: appViewModel.webDavAudioRepeatMode === "off"
                Accessible.name: t("webdav.repeatOff")
                onClicked: appViewModel.webDavAudioRepeatMode = "off"
            }

            AudioRepeatButton {
                Layout.fillWidth: true
                Layout.fillHeight: true
                iconKind: "repeatOne"
                selected: appViewModel.webDavAudioRepeatMode === "one"
                Accessible.name: t("webdav.repeatOne")
                onClicked: appViewModel.webDavAudioRepeatMode = "one"
            }

            AudioRepeatButton {
                Layout.fillWidth: true
                Layout.fillHeight: true
                iconKind: "repeatAll"
                selected: appViewModel.webDavAudioRepeatMode === "all"
                Accessible.name: t("webdav.repeatAll")
                onClicked: appViewModel.webDavAudioRepeatMode = "all"
            }
        }
    }

    // The service owns the transfer and file lifetime. QML only sees local files.
    component MusicArtwork: QtObject {
        id: art
        property string coverId
        property string localUrl: ""
        onCoverIdChanged: localUrl = appViewModel.navidrome.artwork(coverId)
        property Connections listener: Connections {
            target: appViewModel.navidrome
            function onArtworkReady(id, url) {
                if (id === art.coverId) art.localUrl = url
            }
        }
    }

    component MusicCover: Rectangle {
        id: sleeve
        property string coverId
        property bool portrait: false
        readonly property string localUrl: artFile.localUrl
        radius: portrait ? width / 2 : Math.min(12, width / 6)
        color: theme.elevated
        MusicArtwork { id: artFile; coverId: sleeve.coverId }
        PosterImage {
            anchors.fill: parent
            radius: sleeve.radius
            imageUrl: sleeve.localUrl
            hasOverlayBorder: true
            fallbackText: "\u266B"
        }
        Rectangle {
            anchors.fill: parent
            radius: sleeve.radius
            color: "transparent"
            border.color: root.withAlpha(theme.text, 0.09)
        }
    }

    component MusicNavIcon: Canvas {
        property string kind
        property color ink
        onInkChanged: requestPaint()
        onKindChanged: requestPaint()
        antialiasing: true
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.scale(width / 24, height / 24)
            c.lineWidth = 1.8
            c.lineJoin = "round"
            c.lineCap = "round"
            c.strokeStyle = ink
            c.fillStyle = ink
            c.beginPath()
            if (kind === "newest") {
                c.moveTo(3, 14); c.lineTo(3, 12); c.arc(12, 12, 9, Math.PI, Math.PI * 2)
                c.lineTo(21, 14); c.stroke()
                c.beginPath(); c.roundedRect(3, 12, 5, 8, 2, 2); c.roundedRect(16, 12, 5, 8, 2, 2)
            } else if (kind === "albums") {
                c.roundedRect(2, 2, 8, 8, 2, 2); c.roundedRect(14, 2, 8, 8, 2, 2)
                c.roundedRect(2, 14, 8, 8, 2, 2); c.roundedRect(14, 14, 8, 8, 2, 2)
            } else if (kind === "artists") {
                c.arc(12, 7, 4, 0, 2 * Math.PI)
                c.moveTo(4, 21); c.bezierCurveTo(4, 11, 20, 11, 20, 21); c.closePath()
            } else if (kind === "lyrics") {
                c.moveTo(6, 3); c.lineTo(18, 3); c.quadraticCurveTo(22, 3, 22, 7)
                c.lineTo(22, 14); c.quadraticCurveTo(22, 18, 18, 18)
                c.lineTo(12, 18); c.lineTo(7, 22); c.lineTo(7, 18)
                c.lineTo(6, 18); c.quadraticCurveTo(2, 18, 2, 14)
                c.lineTo(2, 7); c.quadraticCurveTo(2, 3, 6, 3)
                c.moveTo(7, 8); c.lineTo(17, 8); c.moveTo(7, 13); c.lineTo(13, 13)
            } else if (kind === "playlists") {
                c.moveTo(3, 5); c.lineTo(18, 5); c.moveTo(3, 10); c.lineTo(11, 10)
                c.moveTo(3, 15); c.lineTo(9, 15); c.moveTo(18, 18); c.lineTo(18, 9); c.lineTo(22, 10)
                c.moveTo(18, 18); c.arc(15, 18, 3, 0, 2 * Math.PI)
            } else if (kind === "frequent") {
                for (let i = 0; i < 5; i++) {
                    const h = [3, 6, 10, 5, 2][i]
                    c.moveTo(3 + 4.5 * i, 12 - h); c.lineTo(3 + 4.5 * i, 12 + h)
                }
            } else if (kind === "search") {
                c.arc(10, 10, 7, 0, Math.PI * 2); c.moveTo(15, 15); c.lineTo(21, 21)
            } else if (kind === "add" || kind === "remove") {
                c.lineWidth = 2.2
                c.moveTo(4, 12); c.lineTo(20, 12)
                if (kind === "add") { c.moveTo(12, 4); c.lineTo(12, 20) }
            } else if (kind === "addAlbum") {
                c.moveTo(3, 5); c.lineTo(19, 5); c.moveTo(3, 11); c.lineTo(11, 11)
                c.moveTo(3, 17); c.lineTo(9, 17); c.moveTo(13, 16); c.lineTo(22, 16)
                c.moveTo(17.5, 11.5); c.lineTo(17.5, 20.5)
            } else if (kind === "check") {
                c.lineWidth = 2.5
                c.moveTo(4, 12); c.lineTo(10, 18); c.lineTo(20, 6)
            } else {
                c.moveTo(12, 21); c.bezierCurveTo(-9, 8, 7, -2, 12, 7)
                c.bezierCurveTo(17, -2, 33, 8, 12, 21)
                if (kind === "filled") c.fill()
            }
            c.stroke()
        }
    }

    component MusicActionButton: Button {
        id: musicAction
        required property string glyph
        required property string description
        property bool confirmed: false
        readonly property bool favorite: glyph === "filled" || glyph === "favorites"
        readonly property bool accented: glyph === "filled" || (confirmed && !favorite)
        readonly property color accent: root.serviceAccentColor("Navidrome")
        readonly property bool animate: appViewModel.pageTransitionsEnabled
        implicitWidth: 42
        implicitHeight: 42
        padding: 0
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        Accessible.name: description
        Accessible.checkable: favorite
        Accessible.checked: glyph === "filled"
        ToolTip.visible: hovered && !down && !playlistDialog.visible
        ToolTip.delay: 600
        ToolTip.text: description

        background: Item {
            Rectangle {
                anchors.centerIn: parent
                width: 32
                height: width
                radius: width / 2
                color: musicAction.down ? root.withAlpha(musicAction.accent, 0.21)
                    : musicAction.hovered || musicAction.visualFocus ? root.withAlpha(musicAction.accent, 0.15)
                    : musicAction.accented ? root.withAlpha(musicAction.accent, 0.10)
                    : root.withAlpha(theme.text, darkTheme ? 0.075 : 0.055)
                border.width: musicAction.visualFocus ? 2 : 0
                border.color: musicAction.accent
                scale: musicAction.down ? 0.88 : musicAction.hovered ? 1.06 : 1
                Behavior on color { enabled: musicAction.animate; ColorAnimation { duration: 130 } }
                Behavior on scale { enabled: musicAction.animate; NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
            }
            Rectangle {
                anchors.centerIn: parent
                width: 40
                height: width
                radius: width / 2
                color: "transparent"
                border.width: 1.5
                border.color: musicAction.accent
                opacity: pulse.running ? 0.55 * (1 - pulseProgress) : 0
                scale: 0.58 + 0.42 * pulseProgress
                property real pulseProgress: 1
                NumberAnimation on pulseProgress {
                    id: pulse
                    running: musicAction.confirmed && musicAction.animate
                    from: 0
                    to: 1
                    duration: 380
                    easing.type: Easing.OutQuad
                }
            }
        }
        contentItem: Item {
            scale: musicAction.down ? 0.79 : 1
            Behavior on scale { enabled: musicAction.animate; NumberAnimation { duration: 90 } }
            MusicNavIcon {
                anchors.centerIn: parent
                width: musicAction.favorite ? 18 : 20
                height: width
                kind: musicAction.confirmed && !musicAction.favorite ? "check" : musicAction.glyph
                ink: musicAction.accented || musicAction.hovered || musicAction.visualFocus || musicAction.down
                    ? musicAction.accent : theme.muted
                Behavior on ink { enabled: musicAction.animate; ColorAnimation { duration: 120 } }
                scale: rebound.running ? bounceScale : 1
                property real bounceScale: 1
                NumberAnimation on bounceScale {
                    id: rebound
                    running: musicAction.confirmed && musicAction.animate
                    from: 0.62
                    to: 1
                    duration: 360
                    easing.type: Easing.OutBack
                    easing.overshoot: 3.6
                }
            }
        }
    }

    component AudioPanelButton: Button {
        required property Item surface
        id: panelButton
        required property string panel
        required property string glyph
        readonly property bool selected: surface.sidePanel === panel
        width: 42
        height: 38
        padding: 9
        hoverEnabled: true
        Accessible.name: t("music." + panel)
        Accessible.checkable: true
        Accessible.checked: selected
        onClicked: surface.sidePanel = selected ? "" : panel
        contentItem: MusicNavIcon {
            kind: panelButton.glyph
            ink: panelButton.selected ? theme.bg : theme.text
        }
        background: Rectangle {
            radius: 11
            color: panelButton.selected ? theme.text
                : panelButton.hovered ? theme.elevated : surface.glass
            border.color: panelButton.visualFocus ? theme.mediaFocus : "transparent"
        }
    }

    component AudioLyrics: Item {
        id: sheet
        required property real position
        signal seekRequested(real seconds)
        readonly property var library: appViewModel.navidrome
        readonly property string status: library.lyricsState
        readonly property bool timed: status === "timed"
        // Clicking a timed lyric line seeks to its exact boundary; audio packet
        // boundaries (e.g. WAV/FLAC/MP3 frames while paused) can settle a few
        // milliseconds before the boundary. Hold the clicked line within that
        // packet-rounding window until playback crosses it or seeks elsewhere.
        property int soughtLine: -1
        property real soughtTime: -1
        property bool soughtReached: false
        readonly property bool holdSoughtLine: soughtLine >= 0 && soughtTime >= 0
            && position >= soughtTime - 0.3 && position < soughtTime
        readonly property int activeLine: !visible || !timed ? -1
            : holdSoughtLine ? soughtLine : library.lyricIndex(position)
        readonly property bool animate: appViewModel.pageTransitionsEnabled
        property bool browsing: false
        function followNow() {
            lines.cancelFlick()
            resumeFollow.stop()
            browsing = false
        }
        onPositionChanged: {
            if (soughtLine < 0) return
            if (holdSoughtLine) {
                soughtReached = true
            } else if (position >= soughtTime + 0.05 || (soughtReached && position < soughtTime - 0.3)) {
                soughtLine = -1
                soughtTime = -1
                soughtReached = false
            }
        }
        onVisibleChanged: {
            library.setLyricsVisible(visible)
            if (!visible) followNow()
        }
        onStatusChanged: {
            if (status !== "timed" && browsing) followNow()
            soughtLine = -1
            soughtTime = -1
            soughtReached = false
        }
        Connections {
            target: sheet.library
            function onLyricsChanged() {
                sheet.soughtLine = -1
                sheet.soughtTime = -1
                sheet.soughtReached = false
            }
        }
        Timer {
            id: resumeFollow
            interval: 4500
            onTriggered: sheet.browsing = false
        }

        ListView {
            id: lines
            objectName: "audioLyricsList"
            anchors.fill: parent
            clip: true
            model: sheet.visible ? sheet.library.lyrics : null
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            readonly property int followIndex: highlightRangeMode === ListView.ApplyRange ? Math.max(0, sheet.activeLine) : -1
            // ListView selects row zero on model reset, including when reopening
            // a song halfway through. Reapply the playback target after layout.
            function followPlayback() {
                currentIndex = count > 0 ? followIndex : -1
            }
            onFollowIndexChanged: Qt.callLater(followPlayback)
            onModelChanged: Qt.callLater(followPlayback)
            readonly property real focusY: Math.round(height * 0.26)
            preferredHighlightBegin: focusY
            preferredHighlightEnd: focusY + 1
            // ApplyRange can snap the viewport back on wheel release even with
            // currentIndex cleared. Restore the range before selecting a line.
            highlightRangeMode: sheet.timed && !sheet.browsing ? ListView.ApplyRange : ListView.NoHighlightRange
            highlightMoveVelocity: -1
            highlightMoveDuration: sheet.animate ? 440 : 0
            highlightResizeDuration: 0
            header: Item { width: 1; height: sheet.timed ? lines.focusY : 12 }
            footer: Item { width: 1; height: sheet.timed ? lines.height - lines.focusY : 12 }
            onMovementStarted: {
                if (!sheet.timed) return
                resumeFollow.stop()
                sheet.browsing = true
            }
            onMovementEnded: if (sheet.browsing) resumeFollow.restart()
            delegate: Button {
                id: lyric
                required property int index
                required property string modelData
                readonly property bool activeLine: index === sheet.activeLine
                readonly property bool interactive: sheet.timed && modelData.length > 0
                readonly property bool emphasized: activeLine || (interactive && (hovered || visualFocus))
                readonly property real centerY: y - lines.contentY + height / 2
                readonly property real edgeFade: height > lines.height * 0.45 ? 1 : Math.min(1, Math.max(0,
                    Math.min(centerY, lines.height - centerY) / (lines.height * 0.17)))
                readonly property int sung: activeLine ? sheet.library.sungLength(index, sheet.position) : -1
                width: lines.width
                height: words.implicitHeight + verticalPadding * 2
                horizontalPadding: 16
                verticalPadding: Math.round(words.font.pixelSize * (sheet.timed ? 0.56 : 0.32))
                enabled: interactive
                hoverEnabled: interactive
                focusPolicy: interactive ? Qt.StrongFocus : Qt.NoFocus
                Accessible.name: modelData
                opacity: sheet.timed && !sheet.browsing ? edgeFade : 1
                onClicked: {
                    if (!interactive) return
                    sheet.followNow()
                    var target = sheet.library.lyricTime(index)
                    sheet.soughtLine = index
                    sheet.soughtTime = target
                    sheet.soughtReached = false
                    sheet.seekRequested(target)
                }
                background: Rectangle {
                    radius: 16
                    color: root.withAlpha(theme.text, lyric.hovered && lyric.interactive ? 0.075 : 0)
                    border.color: lyric.visualFocus ? theme.mediaFocus : "transparent"
                }
                contentItem: Text {
                    id: words
                    text: lyric.sung >= 0 ? sheet.library.highlightedLyric(lyric.index, lyric.sung,
                        root.withAlpha(theme.text, 0.46)) : lyric.modelData || (sheet.timed ? "•••" : " ")
                    textFormat: lyric.sung >= 0 ? Text.StyledText : Text.PlainText
                    wrapMode: Text.Wrap
                    color: theme.text
                    font.pixelSize: Math.round(Math.min(48, Math.max(25, lines.width * 0.063)))
                    font.weight: Font.Bold
                    transformOrigin: Item.Left
                    scale: lyric.emphasized || !sheet.timed ? 1 : 0.956
                    opacity: lyric.emphasized ? 1 : !sheet.timed || sheet.browsing ? 0.83
                        : lyric.index < sheet.activeLine ? 0.39 : 0.57
                    Behavior on scale { enabled: sheet.animate; NumberAnimation { duration: 330; easing.type: Easing.OutCubic } }
                    Behavior on opacity { enabled: sheet.animate; NumberAnimation { duration: 240 } }
                    // Only soften visible, inactive lines on the accelerated renderer.
                    layer.enabled: GraphicsInfo.api !== GraphicsInfo.Software && sheet.timed && !sheet.browsing
                        && !lyric.emphasized && lyric.edgeFade > 0 && height < lines.height
                    layer.effect: MultiEffect {
                        blurEnabled: true
                        blurMax: 8
                        blur: 0.32
                    }
                }
            }
        }
        ModernButton {
            objectName: "audioLyricsFollow"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 6
            text: t("music.follow")
            visible: sheet.browsing && sheet.timed
            onClicked: sheet.followNow()
        }
        Column {
            anchors.centerIn: parent
            spacing: 16
            visible: !sheet.timed && sheet.status !== "plain"
            MusicNavIcon {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 46
                height: 46
                kind: "lyrics"
                ink: root.withAlpha(theme.text, 0.58)
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                font.pixelSize: 21
                font.weight: Font.DemiBold
                color: theme.text
                text: t(sheet.status === "empty" ? "music.lyricsEmpty"
                    : sheet.status === "error" ? "music.lyricsError" : "music.lyricsLoading")
            }
            ModernButton {
                anchors.horizontalCenter: parent.horizontalCenter
                text: t("music.retry")
                visible: sheet.status === "error"
                onClicked: sheet.library.loadLyrics()
            }
        }
    }

    ModernDialog {
        id: playlistDialog
        objectName: "playlistDialog"
        property string addSource: ""
        property string addedSource: ""
        readonly property var library: appViewModel.navidrome
        property string mode: "newPlaylist"
        property var detail: ({})
        property int songRow: -1
        property string songName: ""
        property string errorKey: ""
        readonly property bool choosing: mode === "addPlaylist"
        readonly property bool editing: mode === "editPlaylist"
        readonly property bool confirming: mode === "deletePlaylist" || mode === "removeSong"
        readonly property bool saving: library.playlistSaving
        title: t("music." + mode)
        width: Math.min(root.width - 48, 454)
        closePolicy: saving ? Popup.NoAutoClose : Popup.CloseOnEscape

        function present(operation, playlist = {}, row = -1, name = "") {
            detail = playlist
            mode = operation
            songRow = row
            songName = name
            errorKey = ""
            playlistFilter.clear()
            playlistName.text = playlist.name || ""
            playlistComment.text = playlist.comment || ""
            playlistPublic.checked = !!playlist["public"]
            open()
        }
        onOpened: {
            addedSource = ""
            if (choosing) playlistFilter.forceActiveFocus()
            else if (!confirming) playlistName.forceActiveFocus()
        }
        onClosed: {
            addSource = ""
            library.clearPlaylistSelection()
            detail = {}
            playlistName.clear()
            playlistComment.clear()
            songName = ""
        }
        Connections {
            target: playlistDialog.library
            function onPlaylistPickerRequested() { playlistDialog.present("addPlaylist") }
            function onPlaylistFailed(reason) { playlistDialog.errorKey = reason }
            function onPlaylistFinished(message) {
                playlistDialog.addedSource = message === "added" || message === "created" ? playlistDialog.addSource : ""
                if (playlistDialog.addedSource) addedTimer.restart()
                playlistDialog.close()
                playlistNotice.text = t("music." + message)
                noticeTimer.restart()
            }
            function onChanged() {
                if (!playlistDialog.library.active) {
                    playlistDialog.close()
                    playlistDialog.addedSource = ""
                    noticeTimer.stop()
                }
            }
        }
        Timer { id: addedTimer; interval: 1400; onTriggered: playlistDialog.addedSource = "" }
        contentItem: ColumnLayout {
            spacing: 12
            enabled: !playlistDialog.saving
            MutedText {
                visible: playlistDialog.library.pendingSongCount > 0
                text: t("music.trackCount").arg(playlistDialog.library.pendingSongCount)
            }
            ModernTextField {
                id: playlistFilter
                Layout.fillWidth: true
                visible: playlistDialog.choosing
                placeholderText: t("music.findPlaylist")
            }
            ListView {
                id: targetPlaylists
                objectName: "targetPlaylists"
                visible: playlistDialog.choosing
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(root.height * 0.36, Math.max(82, count * 54))
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                model: visible && !playlistDialog.library.playlistLoading
                    ? playlistDialog.library.playlistChoices(playlistFilter.text) : []
                delegate: Button {
                    id: targetPlaylist
                    required property var modelData
                    width: targetPlaylists.width - 12
                    height: 54
                    padding: 8
                    hoverEnabled: true
                    enabled: modelData.editable
                    opacity: enabled ? 1 : 0.6
                    Accessible.name: modelData.name
                    onClicked: playlistDialog.library.addToPlaylist(modelData.id)
                    background: Rectangle {
                        radius: 9
                        color: targetPlaylist.hovered || targetPlaylist.visualFocus ? theme.controlHover : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: 10
                        MusicCover {
                            Layout.preferredWidth: 38
                            Layout.preferredHeight: 38
                            coverId: targetPlaylist.modelData.cover
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            BodyText {
                                Layout.fillWidth: true
                                text: targetPlaylist.modelData.name
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.weight: Font.DemiBold
                            }
                            MutedText {
                                Layout.fillWidth: true
                                text: [targetPlaylist.modelData.owner, t("music.trackCount").arg(targetPlaylist.modelData.count)].filter(Boolean).join("  ·  ")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                            }
                        }
                        MutedText { text: targetPlaylist.modelData.editable ? "＋" : t("music.readOnly") }
                    }
                }
                LoadingSpinner {
                    anchors.centerIn: parent
                    running: playlistDialog.library.playlistLoading
                    visible: running
                }
                MutedText {
                    anchors.centerIn: parent
                    visible: !targetPlaylists.count && !playlistDialog.library.playlistLoading && !playlistDialog.errorKey
                    text: t(playlistFilter.text ? "music.noResults" : "music.empty")
                }
            }
            ModernTextField {
                id: playlistName
                objectName: "playlistName"
                Layout.fillWidth: true
                visible: playlistDialog.editing || playlistDialog.mode === "newPlaylist"
                placeholderText: t("music.playlistName")
                onAccepted: if (playlistSubmit.enabled) playlistSubmit.clicked()
            }
            ModernTextField {
                id: playlistComment
                Layout.fillWidth: true
                visible: playlistDialog.editing
                placeholderText: t("music.comment")
                onAccepted: if (playlistSubmit.enabled) playlistSubmit.clicked()
            }
            ModernCheckBox {
                id: playlistPublic
                visible: playlistDialog.editing
                text: t("music.public")
            }
            BodyText {
                Layout.fillWidth: true
                visible: playlistDialog.confirming
                text: playlistDialog.mode === "removeSong" ? t("music.removePrompt").arg(playlistDialog.songName)
                    : t("music.deletePrompt").arg(playlistDialog.detail.name || "")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
            }
            MutedText {
                Layout.fillWidth: true
                visible: text.length > 0
                color: theme.destructiveText
                text: playlistDialog.errorKey ? t("music." + playlistDialog.errorKey) : ""
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                ModernButton {
                    visible: playlistDialog.editing
                    danger: true
                    text: t("action.delete")
                    onClicked: {
                        playlistDialog.errorKey = ""
                        playlistDialog.mode = "deletePlaylist"
                    }
                }
                LoadingSpinner { running: playlistDialog.saving; visible: running; implicitWidth: 22; implicitHeight: 22 }
                Item { Layout.fillWidth: true }
                ModernButton {
                    text: t("action.cancel")
                    onClicked: playlistDialog.close()
                }
                ModernButton {
                    id: playlistSubmit
                    objectName: "playlistSubmit"
                    enabled: playlistDialog.choosing ? !playlistDialog.library.playlistLoading
                        : playlistDialog.confirming || playlistName.text.trim().length > 0
                    danger: playlistDialog.confirming
                    accent: !danger
                    text: playlistDialog.choosing ? t("music.newPlaylist") : playlistDialog.editing ? t("action.save")
                        : playlistDialog.mode === "deletePlaylist" ? t("action.delete")
                        : playlistDialog.mode === "removeSong" ? t("action.remove") : t("music.create")
                    onClicked: {
                        playlistDialog.errorKey = ""
                        const library = playlistDialog.library
                        const playlistId = playlistDialog.detail.id
                        if (playlistDialog.choosing) {
                            playlistDialog.mode = "newPlaylist"
                            playlistName.forceActiveFocus()
                        } else if (playlistDialog.editing) {
                            library.editPlaylist(playlistId, playlistName.text, playlistComment.text, playlistPublic.checked)
                        } else if (playlistDialog.mode === "deletePlaylist") {
                            library.deletePlaylist(playlistId)
                        } else if (playlistDialog.mode === "removeSong") {
                            library.removePlaylistSong(playlistId, playlistDialog.songRow)
                        } else library.createPlaylist(playlistName.text)
                    }
                }
            }
        }
    }

    Label {
        id: playlistNotice
        parent: Overlay.overlay
        anchors.horizontalCenter: parent.horizontalCenter
        y: 64
        z: 1100
        padding: 14
        color: theme.text
        visible: noticeTimer.running
        background: Rectangle { color: theme.surface; radius: 12; border.color: theme.controlEdge }
        Timer { id: noticeTimer; interval: 2500 }
    }

    component AddPlayingSongButton: ToolbarGlyphButton {
        visible: appViewModel.navidrome.active
        glyphSource: "qrc:/app/icons/glyphs/plus.svg"
        description: t("music.addPlaylist")
        tooltipVisible: true
        onClicked: appViewModel.navidrome.choosePlayingPlaylist()
    }

    component NavidromePage: RowLayout {
        id: music
        objectName: "navidromePage"
        readonly property var library: appViewModel.navidrome
        readonly property var page: library.page
        readonly property string section: page.section || "newest"
        readonly property var tiles: page.tiles || []
        readonly property var songs: page.songs || []
        readonly property bool featured: section === "newest" && page.number === 1 && tiles.length > 0
        readonly property var hero: featured ? tiles[0] : page.detail || ({})
        readonly property int tileStart: featured && tiles.length > 1 ? 1 : 0
        readonly property color accent: root.serviceAccentColor("Navidrome")
        readonly property bool compact: width < 820
        readonly property var sections: ["newest", "frequent", "albums", "artists", "favorites", "playlists"]
        readonly property bool animate: visible && appViewModel.pageTransitionsEnabled
        readonly property int sectionIndex: sections.indexOf(page.parent || section)
        property int pendingIndex: -1
        property bool selecting: false
        property var selectedRows: []
        property string updatedFavorite: ""
        Timer { id: favoriteTimer; interval: 450; onTriggered: music.updatedFavorite = "" }
        readonly property bool editable: section === "playlist" && !!hero.editable
        function clearSelection() {
            selecting = false
            selectedRows = []
        }
        readonly property int selectedIndex: pendingIndex >= 0 ? pendingIndex : sectionIndex
        property int previousIndex: -1
        spacing: compact ? 16 : 28

        // Move the selection immediately, but reveal the new collection only once it arrives.
        onSectionIndexChanged: {
            if (animate && previousIndex >= 0 && sectionIndex >= 0) {
                contentShift.from = sectionIndex > previousIndex ? 14 : -14
                revealCollection.restart()
            }
            previousIndex = sectionIndex
        }
        Component.onCompleted: previousIndex = sectionIndex
        ParallelAnimation {
            id: revealCollection
            NumberAnimation {
                id: contentShift
                target: collectionOffset
                property: "y"
                to: 0
                duration: 260
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                targets: [collectionTitle, songsList]
                property: "opacity"
                from: 0.42
                to: 1
                duration: 210
                easing.type: Easing.OutCubic
            }
        }
        Connections {
            target: music.library
            function onFavoriteUpdated(songId) {
                music.updatedFavorite = songId
                favoriteTimer.restart()
            }
            function onPlaylistFinished() { music.clearSelection() }
            function onChanged() {
                searchBox.text = music.library.page.query || ""
                music.clearSelection()
            }
            function onBusyChanged() {
                // Busy clears just before the page commits, including on cancellation.
                if (!music.library.busy && music.pendingIndex >= 0)
                    Qt.callLater(function() { if (!music.library.busy) music.pendingIndex = -1 })
            }
        }

        ColumnLayout {
            Layout.preferredWidth: music.compact ? 54 : 186
            Layout.maximumWidth: Layout.preferredWidth
            Layout.fillHeight: true
            spacing: 6
            Label {
                Layout.leftMargin: 12
                Layout.bottomMargin: 7
                text: t("music.library")
                visible: !music.compact
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: theme.muted
            }
            Item {
                id: navRail
                readonly property int rowHeight: 44
                readonly property int step: rowHeight + 6
                Layout.fillWidth: true
                Layout.preferredHeight: music.sections.length * step - 6
                Rectangle {
                    objectName: "musicNavSelection"
                    width: parent.width
                    height: navRail.rowHeight
                    radius: 12
                    y: Math.max(0, music.selectedIndex) * navRail.step
                    opacity: music.selectedIndex >= 0 ? 1 : 0
                    color: root.withAlpha(music.accent, darkTheme ? 0.18 : 0.10)
                    Behavior on y {
                        enabled: music.animate
                        NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
                    }
                    Behavior on opacity { enabled: music.animate; NumberAnimation { duration: 130 } }
                }
                Repeater {
                    model: music.sections
                    delegate: Button {
                        id: navRow
                        required property int index
                        required property string modelData
                        objectName: "musicNav_" + modelData
                        readonly property bool chosen: music.selectedIndex === index
                        width: navRail.width
                        height: navRail.rowHeight
                        y: index * navRail.step
                        hoverEnabled: true
                        text: t("music." + modelData)
                        ToolTip.visible: music.compact && hovered
                        ToolTip.text: text
                        onClicked: {
                            music.pendingIndex = index
                            music.library.browse(modelData)
                        }
                        background: Rectangle {
                            radius: 12
                            color: root.withAlpha(theme.elevatedHover, navRow.hovered && !navRow.chosen ? 0.72 : 0)
                            border.color: navRow.visualFocus ? music.accent : "transparent"
                            Behavior on color { enabled: music.animate; ColorAnimation { duration: 120 } }
                        }
                        contentItem: RowLayout {
                            spacing: 11
                            MusicNavIcon {
                                Layout.leftMargin: music.compact ? 0 : 7
                                Layout.alignment: Qt.AlignCenter
                                Layout.preferredWidth: 21
                                Layout.preferredHeight: 21
                                kind: navRow.modelData
                                ink: music.accent
                                scale: navRow.down ? 0.90 : navRow.chosen ? 1.08 : 1
                                Behavior on scale {
                                    enabled: music.animate
                                    NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: !music.compact
                                text: navRow.text
                                color: navRow.chosen ? music.accent : theme.text
                                Behavior on color { enabled: music.animate; ColorAnimation { duration: 160 } }
                                font.pixelSize: 14
                                font.weight: navRow.chosen ? Font.DemiBold : Font.Medium
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
            Item { Layout.fillHeight: true }
        }
        Rectangle { Layout.fillHeight: true; implicitWidth: 1; color: theme.border }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 18
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Label {
                    id: collectionTitle
                    Layout.fillWidth: true
                    text: t("music." + music.section)
                    font.pixelSize: music.compact ? 23 : 29
                    font.bold: true
                    color: theme.text
                    elide: Text.ElideRight
                }
                LoadingSpinner { running: music.library.busy; visible: running; implicitWidth: 24; implicitHeight: 24 }
                ModernButton {
                    visible: music.selecting
                    enabled: music.selectedRows.length > 0
                    accent: true
                    text: t("music.addPlaylist") + " (" + music.selectedRows.length + ")"
                    onClicked: music.library.choosePlaylist(music.selectedRows)
                }
                ModernButton {
                    visible: music.songs.length > 0
                    text: t(music.selecting ? "action.cancel" : "music.selectSongs")
                    onClicked: {
                        if (music.selecting) music.clearSelection()
                        else music.selecting = true
                    }
                }
                ToolbarGlyphButton {
                    objectName: "playlistManage"
                    visible: !music.selecting && (music.section === "playlists" || music.editable)
                    glyphSource: music.editable ? "qrc:/app/icons/glyphs/pencil.svg" : "qrc:/app/icons/glyphs/plus.svg"
                    description: t(music.editable ? "music.editPlaylist" : "music.newPlaylist")
                    tooltipVisible: true
                    enabled: !music.library.busy
                    onClicked: music.editable ? playlistDialog.present("editPlaylist", music.hero)
                        : playlistDialog.present("newPlaylist")
                }
                ModernTextField {
                    id: searchBox
                    objectName: "navidromeSearch"
                    visible: !music.selecting
                    Layout.preferredWidth: Math.max(150, Math.min(310, songsList.width * 0.4))
                    placeholderText: t("music.find")
                    leftPadding: 36
                    rightPadding: 28
                    maximumLength: 256
                    onAccepted: music.library.search(text)
                    MusicNavIcon { x: 11; anchors.verticalCenter: parent.verticalCenter; width: 17; height: 17; ink: theme.muted; kind: "search" }
                    ToolButton {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        text: "×"
                        visible: searchBox.text.length > 0
                        onClicked: {
                            searchBox.clear()
                            if (music.section === "search") music.library.browse("newest")
                        }
                    }
                }
                ToolbarGlyphButton {
                    glyphSource: "qrc:/app/icons/glyphs/refresh.svg"
                    description: t("action.refresh")
                    enabled: !music.library.busy
                    onClicked: music.library.refresh()
                }
            }

            ListView {
                id: songsList
                transform: Translate { id: collectionOffset }
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true
                model: music.songs
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                readonly property real available: width - 14
                readonly property string locationKey: music.section + (music.page.query || "") + (music.hero.id || "") + music.page.number
                onLocationKeyChanged: Qt.callLater(positionViewAtBeginning)
                header: Column {
                    width: songsList.available
                    spacing: 18
                    Item {
                        id: banner
                        width: parent.width
                        visible: !!music.hero.id
                        height: visible ? Math.max(190, Math.min(268, width * 0.29)) : 0
                        Rectangle {
                            anchors.fill: parent
                            radius: 18
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#512436" }
                                GradientStop { position: 1; color: "#231C31" }
                            }
                        }
                        PosterImage {
                            anchors.fill: parent
                            visible: imageStatus === Image.Ready
                            radius: 18
                            hasOverlayBorder: true
                            imageUrl: heroArt.localUrl
                            opacity: 0.65
                        }
                        Rectangle {
                            anchors.fill: parent
                            radius: 18
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: "#DD151221" }
                                GradientStop { position: 0.63; color: "#AB17131E" }
                                GradientStop { position: 1.0; color: "#18101620" }
                            }
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: Math.round(banner.height * 0.105)
                            spacing: Math.round(banner.height * 0.12)
                            MusicCover {
                                id: heroArt
                                Layout.preferredHeight: parent.height
                                Layout.preferredWidth: parent.height
                                coverId: music.hero.cover || ""
                                portrait: music.section === "artist"
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 7
                                Label {
                                    text: music.featured ? t("music.featured") : t("music." + music.section)
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    font.letterSpacing: 1
                                    color: "#ffbfcc"
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: music.hero.name || ""
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.pixelSize: Math.round(banner.height * 0.145)
                                    font.bold: true
                                    color: "#ffffff"
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: [music.hero.artist, music.hero.year, music.hero.genre, music.hero.owner,
                                        music.section === "playlist" && !music.editable ? t("music.readOnly") : "",
                                        music.hero["public"] ? t("music.public") : "", music.hero.comment,
                                        music.hero.count ? t(music.section === "artist" ? "music.albumCount" : "music.trackCount").arg(music.hero.count) : ""].filter(Boolean).join("  ·  ")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.pixelSize: 14
                                    color: "#e8ffffff"
                                }
                                RowLayout {
                                    visible: music.featured || music.songs.length > 0
                                    Layout.topMargin: 10
                                    spacing: 10
                                    ModernButton {
                                        objectName: "navidromeHeroPlay"
                                        text: "▶  " + t("action.play")
                                        accent: true
                                        enabled: !music.library.busy
                                        onClicked: music.featured ? music.library.openTile(0, true) : music.library.play(0, false)
                                    }
                                    ModernButton {
                                        text: music.featured ? t("music.open") : t("music.shuffle")
                                        onClicked: music.featured ? music.library.openTile(0, false) : music.library.play(0, true)
                                    }
                                }
                            }
                        }
                    }
                    Label {
                        visible: music.featured
                        text: t("music.recent")
                        font.pixelSize: 21
                        font.bold: true
                        color: theme.text
                    }
                    Grid {
                        id: sleeveGrid
                        width: parent.width
                        visible: music.tiles.length > music.tileStart
                        columns: Math.max(2, Math.floor((width + 18) / 178))
                        columnSpacing: 18
                        rowSpacing: 20
                        readonly property int tileSize: Math.floor((width - columnSpacing * (columns - 1)) / columns)
                        Repeater {
                            model: music.tiles
                            delegate: Button {
                                id: tile
                                required property var modelData
                                required property int index
                                visible: index >= music.tileStart
                                width: sleeveGrid.tileSize
                                height: width + 51
                                hoverEnabled: true
                                padding: 0
                                Accessible.name: modelData.name
                                onClicked: music.library.openTile(index, false)
                                background: Item {}
                                contentItem: Column {
                                    spacing: 5
                                    MusicCover {
                                        width: tile.width
                                        height: width
                                        coverId: tile.modelData.cover
                                        portrait: tile.modelData.kind === "artist"
                                        scale: tile.down ? 0.98 : tile.hovered || tile.visualFocus ? 1.02 : 1
                                        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                                        Button {
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            anchors.margins: 10
                                            width: 40; height: 40
                                            visible: tile.modelData.kind !== "artist" && (tile.hovered || tile.visualFocus || hovered || visualFocus)
                                            hoverEnabled: true
                                            Accessible.name: t("action.play")
                                            onClicked: music.library.openTile(tile.index, true)
                                            background: Rectangle { radius: 20; color: theme.mediaAccent }
                                            contentItem: AudioControlIcon { iconColor: theme.mediaInk }
                                        }
                                    }
                                    Label {
                                        width: parent.width
                                        topPadding: 3
                                        text: tile.modelData.name
                                        textFormat: Text.PlainText
                                        color: tile.hovered || tile.visualFocus ? music.accent : theme.text
                                        font.pixelSize: 14
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        width: parent.width
                                        text: tile.modelData.kind === "album" ? tile.modelData.artist || t("music.album")
                                            : t(tile.modelData.kind === "artist" ? "music.albumCount" : "music.trackCount").arg(tile.modelData.count)
                                        textFormat: Text.PlainText
                                        color: theme.muted
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                    }
                    RowLayout {
                        visible: music.songs.length > 0
                        width: parent.width
                        Label {
                            Layout.fillWidth: true
                            text: t("music.tracks") + "  ·  " + music.songs.length
                            font.pixelSize: 18
                            font.bold: true
                            color: theme.text
                        }
                        MusicActionButton {
                            objectName: "playlistAddAlbum"
                            visible: !music.selecting && music.section === "album"
                            glyph: "addAlbum"
                            description: t("music.addAlbum")
                            readonly property string sourceKey: "album:" + music.hero.id
                            confirmed: playlistDialog.addedSource === sourceKey
                            onClicked: {
                                playlistDialog.addSource = sourceKey
                                music.library.chooseAlbumPlaylist()
                            }
                        }
                        ModernButton {
                            visible: !music.hero.id && !music.selecting
                            text: t("music.shuffle")
                            onClicked: music.library.play(0, true)
                        }
                    }
                    Label {
                        width: parent.width
                        topPadding: 52
                        horizontalAlignment: Text.AlignHCenter
                        visible: !music.library.busy && !music.tiles.length && !music.songs.length
                        text: t(music.section === "search" ? "music.noResults" : "music.empty")
                        color: theme.muted
                    }
                    Item { height: 1; width: 1 }
                }
                delegate: Item {
                    id: songRow
                    required property int index
                    required property var modelData
                    width: songsList.available
                    height: 60
                    readonly property bool playing: appViewModel.webDavAudioPlaybackActive && playerPageInstance.libraryTrack.id === modelData.id
                    readonly property bool selected: music.selectedRows.includes(index)
                    Button {
                        id: rowAction
                        anchors.fill: parent
                        hoverEnabled: true
                        Accessible.name: songRow.modelData.name
                        onClicked: {
                            if (!music.selecting) music.library.play(songRow.index, false)
                            else music.selectedRows = songRow.selected ? music.selectedRows.filter(row => row !== songRow.index)
                                : music.selectedRows.concat([songRow.index])
                        }
                        background: Rectangle {
                            radius: 10
                            color: songRow.selected || songRow.playing ? root.withAlpha(music.accent, 0.12)
                                : rowAction.hovered || rowAction.visualFocus ? theme.elevated : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 12
                            Label {
                                Layout.preferredWidth: 34
                                horizontalAlignment: Text.AlignHCenter
                                text: music.selecting ? (songRow.selected ? "✓" : "○")
                                    : rowAction.hovered || songRow.playing ? "▶" : songRow.index + 1
                                color: songRow.playing || rowAction.hovered ? music.accent : theme.subtle
                            }
                            MusicCover {
                                visible: music.section !== "album"
                                Layout.preferredWidth: 42
                                Layout.preferredHeight: 42
                                coverId: visible ? songRow.modelData.cover : ""
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    text: songRow.modelData.name
                                    textFormat: Text.PlainText
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                    color: songRow.playing ? music.accent : theme.text
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: songRow.modelData.artist || songRow.modelData.album
                                    textFormat: Text.PlainText
                                    font.pixelSize: 12
                                    color: theme.muted
                                    elide: Text.ElideRight
                                }
                            }
                            Label {
                                text: root.formatPlaybackTime(songRow.modelData.duration)
                                color: theme.muted
                                font.pixelSize: 12
                            }
                            Item { Layout.preferredWidth: music.selecting ? 0 : songActions.width }
                        }
                    }
                    Row {
                        id: songActions
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !music.selecting
                        MusicActionButton {
                            visible: music.editable
                            glyph: "remove"
                            description: t("music.removeSong")
                            onClicked: playlistDialog.present("removeSong", music.hero, songRow.index, songRow.modelData.name)
                        }
                        MusicActionButton {
                            objectName: "playlistAddSong_" + songRow.index
                            glyph: "add"
                            description: t("music.addPlaylist")
                            readonly property string sourceKey: songsList.locationKey + ":" + songRow.index + ":" + songRow.modelData.id
                            confirmed: playlistDialog.addedSource === sourceKey
                            onClicked: {
                                playlistDialog.addSource = sourceKey
                                music.library.choosePlaylist([songRow.index])
                            }
                        }
                        MusicActionButton {
                            objectName: "favoriteSong_" + songRow.index
                            glyph: songRow.modelData.starred ? "filled" : "favorites"
                            description: t(songRow.modelData.starred ? "music.unstar" : "music.star")
                            confirmed: music.updatedFavorite === songRow.modelData.id
                            onClicked: music.library.toggleFavorite(songRow.index)
                        }
                    }
                }
                footer: Item {
                    width: songsList.available
                    height: (music.page.more || music.page.number > 1 ? 76 : 0) + (appViewModel.webDavAudioPlaybackActive ? 110 : 0)
                    Row {
                        visible: music.page.more || music.page.number > 1
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 12
                        ModernButton { text: t("music.prev"); enabled: music.page.number > 1; onClicked: music.library.changePage(-1) }
                        ModernButton { text: t("music.next"); enabled: !!music.page.more; onClicked: music.library.changePage(1) }
                    }
                }
            }
        }
    }

    component WebDavAudioMiniPlayer: Item {
        id: miniPlayer
        objectName: "audioMiniPlayer"
        required property Item playerPage
        readonly property alias coverSample: miniPlayerCoverImage
        readonly property alias surfaceGradient: miniSurface.gradient
        readonly property Item paletteSource: playerPage.audioPalette
        readonly property color accent: Qt.tint(theme.text,
            root.withAlpha(paletteSource.leftTint, darkTheme ? 0.36 : 0.51))
        readonly property color secondary: root.withAlpha(theme.text, darkTheme ? 0.76 : 0.72)
        readonly property real progress: playerPage.audioDuration > 0
            ? Math.max(0, Math.min(1, playerPage.audioPosition / playerPage.audioDuration)) : 0
        property bool placementInitialized: false
        property bool manuallyPositioned: false
        readonly property real safeMargin: 22
        readonly property real corner: 21

        width: Math.min(412, Math.max(348, parent ? parent.width * 0.34 : 360))
        height: 94

        // Keep the shadow local to the card, including on the software renderer.
        Repeater {
            model: 7
            delegate: Rectangle {
                required property int index
                anchors.fill: parent
                anchors.margins: -1.6 * index
                transform: Translate { y: 3 + index * 0.65 }
                radius: miniPlayer.corner + index * 1.6
                color: Qt.rgba(0.03, 0.035, 0.07, (darkTheme ? 0.085 : 0.035) * (1 - index / 7))
            }
        }
        Rectangle {
            id: miniSurface
            objectName: "miniPlayerSurface"
            anchors.fill: parent
            radius: miniPlayer.corner
            readonly property color sleeveTone: Qt.tint(theme.surface,
                root.withAlpha(miniPlayer.paletteSource.leftTint, darkTheme ? 0.46 : 0.60))
            readonly property color buttonTone: Qt.tint(theme.surface,
                root.withAlpha(miniPlayer.paletteSource.rightTint, darkTheme ? 0.30 : 0.44))
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: miniSurface.sleeveTone }
                GradientStop {
                    position: 0.54
                    color: Qt.tint(theme.surface, root.withAlpha(miniPlayer.paletteSource.centerTint, darkTheme ? 0.22 : 0.29))
                }
                GradientStop { position: 1; color: miniSurface.buttonTone }
            }
            border.color: root.withAlpha("#ffffff", darkTheme ? 0.16 : 0.66)
        }

        function clampPosition() {
            if (!parent || !placementInitialized) {
                return
            }
            x = Math.max(safeMargin, Math.min(x, parent.width - width - safeMargin))
            y = Math.max(safeMargin, Math.min(y, parent.height - height - safeMargin))
        }

        function ensurePlacement() {
            if (!visible || !parent) {
                return
            }
            if (!placementInitialized || !manuallyPositioned) {
                x = Math.max(safeMargin, parent.width - width - safeMargin)
                y = Math.max(safeMargin, parent.height - height - safeMargin)
                placementInitialized = true
                return
            }
            clampPosition()
        }

        onVisibleChanged: ensurePlacement()
        onWidthChanged: Qt.callLater(ensurePlacement)
        onHeightChanged: Qt.callLater(ensurePlacement)
        Component.onCompleted: Qt.callLater(ensurePlacement)

        Connections {
            target: miniPlayer.parent
            function onWidthChanged() { miniPlayer.ensurePlacement() }
            function onHeightChanged() { miniPlayer.ensurePlacement() }
        }

        DragHandler {
            id: miniPlayerDrag
            target: miniPlayer
            xAxis.minimum: miniPlayer.safeMargin
            xAxis.maximum: Math.max(miniPlayer.safeMargin,
                                    miniPlayer.parent ? miniPlayer.parent.width - miniPlayer.width - miniPlayer.safeMargin : miniPlayer.safeMargin)
            yAxis.minimum: miniPlayer.safeMargin
            yAxis.maximum: Math.max(miniPlayer.safeMargin,
                                    miniPlayer.parent ? miniPlayer.parent.height - miniPlayer.height - miniPlayer.safeMargin : miniPlayer.safeMargin)
            cursorShape: active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            onActiveChanged: {
                if (!active) {
                    miniPlayer.manuallyPositioned = true
                    miniPlayer.clampPosition()
                }
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 10

            Button {
                id: miniOpen
                objectName: "miniPlayerOpen"
                Layout.fillWidth: true
                Layout.preferredHeight: 66
                padding: 0
                hoverEnabled: true
                Accessible.name: t("webdav.openAudioPlayer") + " · " + miniTitle.text
                onClicked: appViewModel.restoreWebDavAudioPlayer()
                background: Rectangle {
                    color: "transparent"
                    radius: 13
                    border.color: miniOpen.visualFocus ? theme.mediaFocus : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 13
                    Rectangle {
                        Layout.preferredWidth: 66
                        Layout.preferredHeight: 66
                        radius: 13
                        opacity: audioMotion.moving ? 0 : 1
                        color: root.withAlpha(theme.text, 0.08)
                        scale: miniOpen.down ? 0.96 : miniOpen.hovered ? 1.035 : 1
                        Behavior on scale {
                            enabled: appViewModel.pageTransitionsEnabled
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }
                        PosterImage {
                            id: miniPlayerCoverImage
                            objectName: "miniPlayerCoverImage"
                            readonly property url source: miniPlayer.playerPage.audioCoverUrl
                            readonly property int status: imageStatus
                            anchors.fill: parent
                            imageUrl: source.toString()
                            radius: parent.radius
                            hasOverlayBorder: true
                            visible: imageStatus === Image.Ready
                        }
                        Label {
                            anchors.centerIn: parent
                            visible: !miniPlayerCoverImage.visible
                            text: "\u266B"
                            font.pixelSize: 28
                            color: miniPlayer.accent
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.rightMargin: 4
                        spacing: 3
                        Label {
                            id: miniTitle
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: miniPlayer.playerPage.audioDisplayTitle || appViewModel.webDavAudioCurrentName
                            textFormat: Text.PlainText
                            font.pixelSize: 16
                            font.bold: true
                            color: theme.text
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: miniPlayer.playerPage.audioDisplayArtist || appViewModel.currentServerName
                            textFormat: Text.PlainText
                            font.pixelSize: 13
                            color: miniPlayer.secondary
                            elide: Text.ElideRight
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 9
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 4
                                radius: 2
                                color: root.withAlpha(theme.text, 0.14)
                                Rectangle {
                                    width: parent.width * miniPlayer.progress
                                    height: parent.height
                                    radius: parent.radius
                                    color: miniPlayer.accent
                                }
                            }
                            Label {
                                text: miniPlayer.playerPage.formatTime(miniPlayer.playerPage.audioPosition)
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                color: miniPlayer.secondary
                            }
                        }
                    }
                }
            }

            AddPlayingSongButton { objectName: "miniPlayerAddSong" }
            AudioTransportButton {
                id: miniTransport
                objectName: "miniPlayerTransport"
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                artworkStyle: true
                primaryAction: true
                loading: miniPlayer.playerPage.audioPlaybackLoading
                iconKind: miniPlayer.playerPage.audioPaused ? "play" : "pause"
                Accessible.name: loading ? t("player.loading")
                    : iconKind === "play" ? t("action.resume") : t("action.pause")
                onClicked: if (!loading) miniPlayer.playerPage.toggleAudioPause()
                background: Rectangle {
                    radius: width / 2
                    color: miniPlayer.accent
                    border.color: miniTransport.visualFocus ? theme.mediaFocus : "transparent"
                }
            }

            Button {
                id: miniPlayerExitButton
                implicitWidth: 28
                implicitHeight: 28
                padding: 6
                hoverEnabled: true
                Accessible.name: t("action.exitPlayback")
                onClicked: miniPlayer.playerPage.stopAudioPlayback()
                contentItem: AudioControlIcon {
                    kind: "close"
                    iconColor: miniPlayerExitButton.hovered ? "#ffffff" : miniPlayer.secondary
                }
                background: Rectangle {
                    radius: width / 2
                    color: miniPlayerExitButton.hovered ? theme.danger : root.withAlpha(theme.text, 0.07)
                    border.color: miniPlayerExitButton.visualFocus ? theme.mediaFocus : "transparent"
                }
            }
        }
    }

    component TransferFilterButton: Button {
        id: filterButton
        property bool selected: false
        implicitHeight: 34
        leftPadding: 10
        rightPadding: 10
        font.pixelSize: 13
        font.bold: selected
        contentItem: Label {
            text: filterButton.text
            color: filterButton.selected ? theme.mediaFocus : filterButton.hovered ? theme.text : theme.muted
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            font: filterButton.font
        }
        background: Rectangle {
            radius: theme.controlRadius
            color: filterButton.selected ? theme.selectionTint
                : filterButton.down ? theme.controlPressed : filterButton.hovered ? theme.elevatedHover : "transparent"
            border.width: filterButton.visualFocus ? 2 : 0
            border.color: theme.mediaFocus
        }
    }

    component FieldSurface: Rectangle {
        required property bool focused
        required property bool hovered
        radius: theme.controlRadius
        color: focused ? theme.controlFill : hovered ? theme.controlHover : theme.input
        border.width: focused ? 2 : 1
        border.color: focused ? theme.mediaFocus : hovered ? theme.hoverEdge : theme.controlEdge
        Behavior on border.color { ColorAnimation { duration: 110 } }
        Behavior on color { ColorAnimation { duration: 110 } }
    }

    component ModernTextField: TextField {
        id: field
        implicitHeight: theme.controlHeight
        hoverEnabled: true
        opacity: enabled ? 1 : 0.55
        color: theme.text
        placeholderTextColor: theme.muted
        selectedTextColor: theme.mediaInk
        selectionColor: theme.mediaAccent
        font.pixelSize: 14
        leftPadding: 12
        rightPadding: 12
        background: FieldSurface {
            focused: field.activeFocus
            hovered: field.hovered
        }
    }

    component MediaServerSearchBar: RowLayout {
        id: mediaServerSearchBar
        spacing: 8

        function focusInput() {
            serverSearchInput.forceActiveFocus()
        }

        function submitSearch() {
            var normalizedText = serverSearchInput.text.trim()
            if (normalizedText.length === 0) {
                return
            }
            appViewModel.serverSearchText = normalizedText
            appViewModel.searchMediaServer()
        }

        ModernTextField {
            id: serverSearchInput
            Layout.fillWidth: true
            implicitHeight: 38
            leftPadding: 36
            rightPadding: serverSearchClear.visible ? 38 : 12
            placeholderText: t("search.serverPlaceholder")
            text: appViewModel.serverSearchText
            onAccepted: mediaServerSearchBar.submitSearch()

            SearchGlyph {
                anchors.left: parent.left
                anchors.leftMargin: 11
                anchors.verticalCenter: parent.verticalCenter
                iconColor: serverSearchInput.activeFocus ? theme.mediaFocus : theme.muted
                z: 2
            }

            Button {
                id: serverSearchClear
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                width: 30
                height: 30
                visible: serverSearchInput.text.length > 0
                text: "×"
                hoverEnabled: true
                z: 2
                ToolTip.visible: hovered
                ToolTip.text: t("search.clear")
                onClicked: appViewModel.clearServerSearch()

                contentItem: Label {
                    text: serverSearchClear.text
                    color: serverSearchClear.hovered ? theme.text : theme.muted
                    font.pixelSize: 17
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }

                background: Rectangle {
                    radius: 6
                    color: serverSearchClear.hovered ? theme.elevatedHover : "transparent"
                }
            }
        }

        ModernButton {
            Layout.preferredWidth: 82
            implicitHeight: 38
            text: t("search.action")
            accent: true
            enabled: serverSearchInput.text.trim().length > 0
            onClicked: mediaServerSearchBar.submitSearch()
        }
    }

    component PinEntryField: Rectangle {
        id: pinEntry
        property alias text: pinInput.text
        property alias placeholderText: pinInput.placeholderText
        signal accepted()

        function forceActiveFocus() {
            pinInput.forceActiveFocus()
        }

        implicitHeight: 52
        radius: 10
        color: theme.input
        border.color: pinInput.activeFocus ? theme.primary : theme.border
        border.width: pinInput.activeFocus ? 2 : 1

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 12
            spacing: 10

            Rectangle {
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                radius: 8
                color: pinInput.activeFocus ? theme.primary : theme.elevated
                border.color: pinInput.activeFocus ? theme.primary : theme.border

                Label {
                    anchors.centerIn: parent
                    text: "\uD83D\uDD12"
                    color: pinInput.activeFocus ? "#ffffff" : theme.muted
                    font.pixelSize: 17
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            TextField {
                id: pinInput
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: theme.text
                placeholderTextColor: theme.subtle
                selectedTextColor: "#ffffff"
                selectionColor: theme.primary
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhDigitsOnly
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.pixelSize: 20
                maximumLength: 12
                validator: RegularExpressionValidator { regularExpression: /^[0-9]*$/ }
                background: Item {}
                onAccepted: pinEntry.accepted()
            }
        }
    }

    component ModernComboBox: ComboBox {
        id: combo
        implicitHeight: theme.controlHeight
        leftPadding: 12
        rightPadding: 36
        hoverEnabled: true
        opacity: enabled ? 1 : 0.55
        font.pixelSize: 14
        contentItem: Label {
            text: combo.displayText
            font: combo.font
            color: theme.text
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            ToolTip.visible: truncated && combo.hovered && !combo.popup.visible
            ToolTip.text: text
            ToolTip.delay: 500
        }
        indicator: Canvas {
            id: comboChevron
            x: combo.width - width - 14
            y: combo.topPadding + (combo.availableHeight - height) / 2
            width: 10
            height: 6
            rotation: combo.popup.visible ? 180 : 0
            property color strokeColor: combo.popup.visible ? theme.mediaFocus : combo.hovered ? theme.text : theme.muted
            onStrokeColorChanged: requestPaint()
            Behavior on rotation { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                ctx.lineWidth = 1.8
                ctx.lineCap = "round"
                ctx.lineJoin = "round"
                ctx.strokeStyle = strokeColor
                ctx.beginPath()
                ctx.moveTo(1, 1)
                ctx.lineTo(width / 2, height - 1)
                ctx.lineTo(width - 1, 1)
                ctx.stroke()
            }
        }
        background: FieldSurface {
            focused: combo.visualFocus || combo.popup.visible
            hovered: combo.hovered
        }
        delegate: ItemDelegate {
            id: comboItem
            required property int index
            readonly property bool current: combo.currentIndex === index
            highlighted: combo.highlightedIndex === index
            hoverEnabled: true
            width: combo.popup.availableWidth
            height: 36
            leftPadding: 10
            rightPadding: 12
            text: combo.textAt(index)

            contentItem: RowLayout {
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    text: comboItem.text
                    color: comboItem.current ? theme.mediaFocus : theme.text
                    font.pixelSize: 14
                    font.weight: comboItem.current ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    ToolTip.visible: truncated && comboItem.hovered
                    ToolTip.text: text
                    ToolTip.delay: 500
                }

                MonochromeIcon {
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    source: "qrc:/app/icons/glyphs/check.svg"
                    visible: comboItem.current
                    iconColor: theme.mediaFocus
                }
            }

            background: Rectangle {
                radius: 8
                color: comboItem.down ? theme.controlPressed
                    : comboItem.highlighted ? theme.selectionTint : "transparent"
            }
        }
        popup: Popup {
            y: combo.height + 6
            width: combo.width
            implicitHeight: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 276)
            padding: 6
            margins: 8
            enter: Transition {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 100; easing.type: Easing.OutCubic }
            }

            contentItem: ListView {
                clip: true
                implicitHeight: contentHeight
                model: combo.delegateModel
                currentIndex: combo.highlightedIndex
                spacing: 2
                highlightRangeMode: ListView.ApplyRange
                highlightMoveDuration: 0
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            }

            background: Rectangle {
                radius: 12
                color: darkTheme ? theme.controlFill : theme.surface
                border.width: 1
                border.color: theme.controlEdge
                layer.enabled: true
                layer.effect: MultiEffect {
                    shadowEnabled: true
                    shadowBlur: 0.9
                    shadowOpacity: darkTheme ? 0.5 : 0.16
                    shadowVerticalOffset: 8
                    shadowColor: "#000000"
                }
            }
        }
    }

    // Apple-style slider: thin capsule track, filled portion, and a knob
    // that grows in on hover / drag. `onMedia` switches to white-on-video
    // colors for the player; otherwise the accent color follows the theme.
    component ModernSlider: Slider {
        id: modernSlider
        property bool onMedia: false
        property bool compactHandle: false
        property color fillColor: onMedia ? "#ffffff" : theme.mediaAccent
        readonly property bool engaged: hovered || pressed || visualFocus
        implicitHeight: 24
        hoverEnabled: true
        padding: 0

        background: Rectangle {
            x: modernSlider.leftPadding
            y: modernSlider.topPadding + (modernSlider.availableHeight - height) / 2
            width: modernSlider.availableWidth
            height: modernSlider.onMedia && modernSlider.engaged ? 6 : 4
            radius: height / 2
            color: modernSlider.onMedia ? "#40ffffff" : root.withAlpha(theme.text, darkTheme ? 0.16 : 0.12)

            Behavior on height { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

            Rectangle {
                width: modernSlider.visualPosition * parent.width
                height: parent.height
                radius: parent.radius
                color: modernSlider.fillColor
            }
        }

        handle: Rectangle {
            readonly property real size: modernSlider.compactHandle ? 12 : modernSlider.onMedia ? 14 : 16
            x: modernSlider.leftPadding + modernSlider.visualPosition * (modernSlider.availableWidth - size)
            y: modernSlider.topPadding + (modernSlider.availableHeight - size) / 2
            width: size
            height: size
            radius: size / 2
            color: "#ffffff"
            border.width: modernSlider.onMedia ? 0 : modernSlider.engaged ? 2 : 1
            border.color: modernSlider.compactHandle ? modernSlider.fillColor
                : modernSlider.engaged ? theme.mediaFocus : root.withAlpha("#000000", 0.12)
            scale: (!modernSlider.onMedia && !modernSlider.compactHandle) || modernSlider.engaged ? (modernSlider.pressed ? 1.15 : 1) : 0
            Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowBlur: 0.5
                shadowOpacity: 0.35
                shadowVerticalOffset: 1
                shadowColor: "#000000"
            }
        }
    }

    component ModernCheckBox: CheckBox {
        id: check
        spacing: 8
        hoverEnabled: true
        opacity: enabled ? 1 : 0.55
        font.pixelSize: 14
        contentItem: Label {
            text: check.text
            color: theme.text
            verticalAlignment: Text.AlignVCenter
            leftPadding: check.indicator.width + check.spacing
            font: check.font
        }
        indicator: Rectangle {
            implicitWidth: 18
            implicitHeight: 18
            radius: 6
            x: 0
            y: parent.height / 2 - height / 2
            color: check.checked ? theme.mediaAccent : check.hovered ? theme.controlHover : theme.input
            border.width: check.visualFocus ? 2 : 1
            border.color: check.visualFocus ? theme.text : check.hovered ? theme.mediaFocus
                : check.checked ? theme.mediaAccent : theme.hoverEdge
            Behavior on color { ColorAnimation { duration: 110 } }
            Label {
                anchors.centerIn: parent
                text: "✓"
                visible: check.checked
                color: theme.mediaInk
                font.pixelSize: 12
                font.bold: true
            }
        }
    }

    component BodyText: Label {
        color: theme.text
        font.pixelSize: 14
    }

    component MutedText: Label {
        color: theme.muted
        font.pixelSize: 13
    }

    component SectionHeader: ColumnLayout {
        property string title: ""
        property string subtitle: ""
        spacing: 3

        Label {
            Layout.fillWidth: true
            text: title
            color: theme.text
            font.pixelSize: theme.headingSize
            font.bold: true
            font.letterSpacing: -0.3
            elide: Text.ElideRight
        }

        MutedText {
            Layout.fillWidth: true
            text: subtitle
            visible: text.length > 0
            elide: Text.ElideRight
        }
    }

    component WindowControlButton: Button {
        id: windowButton
        property string controlType: "minimize"
        readonly property bool closeButton: controlType === "close"
        // Same generated glyph set (icon/glyphs, see scripts/gen_icons.py) and hover plate as
        // ToolbarGlyphButton, so the caption buttons and the page actions read as one row instead of
        // two competing widget styles.
        readonly property url glyphSource: controlType === "minimize"
            ? "qrc:/app/icons/glyphs/minus.svg"
            : controlType === "maximize" ? "qrc:/app/icons/glyphs/square.svg"
                : controlType === "restore" ? "qrc:/app/icons/glyphs/copy.svg"
                    : "qrc:/app/icons/glyphs/x.svg"
        readonly property real platePadding: 4
        readonly property real plateRadius: 10
        // One hairline weight across the whole set; the nominal size is per-glyph because the marks
        // hold different amounts of ink. Rasterized and measured: at 18px the closed shapes land on a
        // 12px ink box while `x` only reaches 10, so close gets 20px to match its neighbours.
        readonly property real glyphSize: controlType === "close" ? 20 : 18

        width: 38
        height: 38
        padding: (height - glyphSize) / 2
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        scale: down ? 0.96 : 1
        ToolTip.visible: hovered && ToolTip.text.length > 0

        contentItem: MonochromeIcon {
            source: windowButton.glyphSource
            iconColor: windowButton.closeButton && windowButton.hovered
                ? "#ffffff"
                : windowButton.hovered || windowButton.activeFocus ? theme.text : theme.muted

            Behavior on iconColor { ColorAnimation { duration: 110 } }
        }

        background: Item {
            Rectangle {
                anchors.centerIn: parent
                width: windowButton.width - 2 * windowButton.platePadding
                height: windowButton.height - 2 * windowButton.platePadding
                radius: windowButton.plateRadius
                color: windowButton.closeButton
                    ? bindingOptimizer.stateColor(
                        windowButton.down,
                        windowButton.hovered,
                        "#b91c2b",
                        "#d9363e",
                        "transparent"
                    )
                    : bindingOptimizer.stateColor(
                        windowButton.down,
                        windowButton.hovered || windowButton.activeFocus,
                        root.withAlpha(theme.text, darkTheme ? 0.18 : 0.12),
                        root.withAlpha(theme.text, darkTheme ? 0.10 : 0.06),
                        "transparent"
                    )

                Behavior on color {
                    ColorAnimation { duration: 110; easing.type: Easing.OutCubic }
                }
            }
        }

        Behavior on scale {
            NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
        }
    }

    component WindowResizeHandle: Item {
        id: resizeHandle
        property int edges: 0
        property int cursorShape: Qt.ArrowCursor

        enabled: root.usesCustomTitleBar
            && root.visibility !== Window.Maximized
            && root.visibility !== Window.FullScreen
        z: 10000

        HoverHandler {
            cursorShape: resizeHandle.cursorShape
        }

        DragHandler {
            target: null
            acceptedButtons: Qt.LeftButton
            onActiveChanged: {
                if (active) {
                    windowAppearanceController.startSystemResize(resizeHandle.edges)
                }
            }
        }
    }

    component ThumbnailLoadingIcon: Item {
        id: loadingIcon
        property bool running: false
        property int iconSize: 26
        property color accentColor: theme.primary
        property bool backgroundVisible: true
        property int step: 0

        width: iconSize
        height: iconSize
        visible: running
        opacity: running ? 1 : 0

        Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

        Rectangle {
            anchors.fill: parent
            visible: loadingIcon.backgroundVisible
            radius: width / 2
            color: darkTheme ? "#b30f1217" : "#d9ffffff"
            border.color: darkTheme ? "#4dffffff" : "#99d8e0ea"
        }

        // A 900 ms RotationAnimator per row keeps the render loop at display
        // refresh for every loading row at once, and a directory of pending
        // M3U8S rows multiplies that into constant full-rate redraws. A step
        // timer turns each spinner into 8 discrete rotations per cycle: the
        // scene graph only updates when a step lands and the render loop
        // stays idle in between. The timer only runs while visible.
        Timer {
            interval: 900 / 8
            running: loadingIcon.visible && loadingIcon.running
            repeat: true
            onTriggered: loadingIcon.step += 1
        }

        Item {
            id: spinnerDots
            anchors.centerIn: parent
            width: Math.max(12, loadingIcon.width - 10)
            height: width
            rotation: loadingIcon.step * 45

            Repeater {
                model: 8

                Rectangle {
                    property real angle: (index * 45 - 90) * Math.PI / 180
                    width: Math.max(2, Math.round(spinnerDots.width * 0.14))
                    height: width
                    radius: width / 2
                    x: spinnerDots.width / 2 - width / 2 + Math.cos(angle) * spinnerDots.width * 0.38
                    y: spinnerDots.height / 2 - height / 2 + Math.sin(angle) * spinnerDots.height * 0.38
                    color: loadingIcon.accentColor
                    opacity: 0.25 + index * 0.08
                }
            }
        }
    }

    component LoadingSpinner: Item {
        property bool running: false

        implicitWidth: 28
        implicitHeight: 28
        visible: running

        ThumbnailLoadingIcon {
            anchors.centerIn: parent
            iconSize: Math.max(16, Math.round(Math.min(parent.width, parent.height)))
            running: parent.running
            backgroundVisible: false
        }
    }

    component PageLoadingPanel: Rectangle {
        id: loadingPanel
        property string title: ""
        property string subtitle: ""

        width: Math.min(360, Math.max(260, parent ? parent.width - 56 : 320))
        height: 136
        radius: 10
        color: darkTheme ? "#e6171c22" : "#f7ffffff"
        border.color: darkTheme ? "#4d6f7b89" : "#d8d8e0ea"
        opacity: visible ? 1 : 0

        Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        Column {
            anchors.centerIn: parent
            width: parent.width - 40
            spacing: 10

            LoadingSpinner {
                anchors.horizontalCenter: parent.horizontalCenter
                running: loadingPanel.visible
                implicitWidth: 36
                implicitHeight: 36
            }

            Label {
                width: parent.width
                text: loadingPanel.title
                color: theme.text
                font.pixelSize: 17
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }

            MutedText {
                width: parent.width
                text: loadingPanel.subtitle
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }
        }
    }

    component PosterImage: Rectangle {
        id: posterFrame
        readonly property bool useMask: GraphicsInfo.api !== GraphicsInfo.Software
        property bool hasOverlayBorder: false
        readonly property int imageStatus: softwarePoster.item ? softwarePoster.item.imageStatus : posterImage.status
        property string imageUrl: ""
        property string fallbackText: "?"
        // tvOS-style focus: a bright inner ring plus a slight lift in light.
        property bool highlighted: false
        radius: 10
        antialiasing: true
        color: "transparent"
        border.color: theme.border
        border.width: 0
        clip: true

        Rectangle {
            anchors.fill: parent
            radius: posterFrame.radius
            visible: posterFrame.imageStatus !== Image.Ready
            gradient: Gradient {
                GradientStop { position: 0.0; color: theme.elevatedHover }
                GradientStop { position: 1.0; color: theme.elevated }
            }
        }

        Image {
            id: posterImage
            anchors.fill: parent
            source: softwarePoster.active ? "" : posterFrame.imageUrl
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            visible: !posterFrame.useMask && !softwarePoster.active
        }

        // Qt Quick's software backend cannot apply the MultiEffect alpha mask.
        Loader {
            id: softwarePoster
            anchors.fill: parent
            active: posterFrame.hasOverlayBorder && !posterFrame.useMask
            sourceComponent: Canvas {
                readonly property url artwork: posterFrame.imageUrl
                property url loadedArtwork
                property int imageStatus: Image.Null
                onArtworkChanged: {
                    if (loadedArtwork.toString()) unloadImage(loadedArtwork)
                    loadedArtwork = artwork
                    imageStatus = artwork.toString() ? Image.Loading : Image.Null
                    if (imageStatus === Image.Loading) {
                        loadImage(artwork)
                        // A cover shared with another Canvas may already be cached.
                        if (isImageLoaded(artwork)) imageStatus = Image.Ready
                    }
                    requestPaint()
                }
                onImageLoaded: {
                    if (isImageLoading(artwork)) return
                    imageStatus = isImageLoaded(artwork) ? Image.Ready : Image.Error
                    requestPaint()
                }
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    if (!isImageLoaded(artwork)) return
                    const pixels = ctx.createImageData(artwork.toString())
                    if (!pixels.width || !pixels.height) return
                    const fit = Math.max(width / pixels.width, height / pixels.height)
                    const w = pixels.width * fit
                    const h = pixels.height * fit
                    ctx.save()
                    ctx.beginPath()
                    ctx.roundedRect(0, 0, width, height, posterFrame.radius, posterFrame.radius)
                    ctx.clip()
                    ctx.drawImage(pixels, (width - w) / 2, (height - h) / 2, w, h)
                    ctx.restore()
                }
            }
        }

        Rectangle {
            id: posterMask
            anchors.fill: parent
            radius: posterFrame.radius
            antialiasing: true
            color: "#ffffff"
            visible: false
            layer.enabled: posterFrame.useMask
            layer.smooth: true
        }

        MultiEffect {
            anchors.fill: parent
            // Keep the mask edge beneath the antialiased outer border.
            anchors.margins: posterFrame.hasOverlayBorder ? 0.5 : 0
            visible: posterFrame.useMask
            source: posterImage
            autoPaddingEnabled: false
            maskEnabled: true
            maskSource: posterMask
        }

        ThumbnailLoadingIcon {
            anchors.centerIn: parent
            iconSize: Math.min(30, Math.max(20, Math.round(Math.min(parent.width, parent.height) * 0.18)))
            running: imageUrl.length > 0 && posterFrame.imageStatus === Image.Loading
        }

        Label {
            anchors.centerIn: parent
            visible: imageUrl.length === 0 || posterFrame.imageStatus === Image.Error
            text: fallbackText
            color: theme.subtle
            font.pixelSize: 38
            font.bold: true
        }

        Rectangle {
            anchors.fill: parent
            radius: posterFrame.radius
            color: "#ffffff"
            opacity: posterFrame.highlighted ? (darkTheme ? 0.07 : 0.04) : 0
            Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            anchors.fill: parent
            radius: posterFrame.radius
            color: "transparent"
            border.width: 2
            border.color: darkTheme ? "#e6ffffff" : theme.primary
            opacity: posterFrame.highlighted ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }
    }

    // Service-dialog form body, driven entirely by `formType` so the add-service
    // dialog can keep one outgoing and one incoming copy alive during the
    // slide transition between service types.
    component ServiceDialogForm: ColumnLayout {
        id: serviceDialogForm
        property string formType: "Emby"
        readonly property bool isIptv: formType === "IPTV"

        spacing: 12

        ModernTextField {
            Layout.fillWidth: true
            placeholderText: t("form.serviceName")
            text: appViewModel.serverName
            onTextChanged: appViewModel.serverName = text
        }

        ModernTextField {
            Layout.fillWidth: true
            visible: !serviceDialogForm.isIptv
            placeholderText: serviceDialogForm.formType === "WebDAV" ? t("form.webDavEndpoint") : t("form.serverUrl")
            inputMethodHints: Qt.ImhUrlCharactersOnly
            text: appViewModel.serverUrl
            onTextChanged: appViewModel.serverUrl = text
        }

        ModernTextField {
            Layout.fillWidth: true
            visible: !serviceDialogForm.isIptv
            placeholderText: t("form.username")
            text: appViewModel.username
            onTextChanged: appViewModel.username = text
        }

        ModernTextField {
            Layout.fillWidth: true
            visible: !serviceDialogForm.isIptv
            placeholderText: t("form.password")
            echoMode: TextInput.Password
            text: appViewModel.password
            onTextChanged: appViewModel.password = text
        }

        RowLayout {
            Layout.fillWidth: true
            visible: serviceDialogForm.isIptv
            spacing: 10

            ModernTextField {
                Layout.fillWidth: true
                readOnly: true
                placeholderText: t("iptv.filePlaceholder")
                text: appViewModel.iptvFilePath
            }

            ModernButton {
                text: t("iptv.chooseFile")
                onClicked: appViewModel.chooseIptvPlaylistFile()
            }
        }

        // Spacer where the old divider sat, keeping the vertical rhythm
        // between the fields and the switches without drawing a line.
        Item {
            Layout.preferredHeight: 1
        }

        ModernSwitch {
            visible: !serviceDialogForm.isIptv
            text: t("form.autoLogin")
            checked: appViewModel.autoLogin
            onToggled: appViewModel.autoLogin = checked
        }

        ModernSwitch {
            visible: !serviceDialogForm.isIptv
            text: t("form.selfSigned")
            checked: appViewModel.trustSelfSignedCertificate
            onToggled: appViewModel.trustSelfSignedCertificate = checked
        }

        // Absorbs the leftover card height so the dialog keeps one fixed size
        // no matter which service type is showing.
        Item { Layout.fillHeight: true }
    }

    // Shared blurred backdrop for modal dialogs. The scene behind a dialog is
    // two siblings: the toolbar (`windowHeader`) and the page under it
    // (`mainPageRoot`). Each is grabbed through its own ShaderEffectSource and
    // drawn at 1:1 geometry so the live page shows through blurred; grabbing
    // only one and stretching it across the overlay reads as a dark halo
    // around the dialog instead of a blurred background.
    Loader {
        parent: windowHeader.parent
        anchors.fill: parent
        z: windowHeader.z + 1
        active: appViewModel.currentView === "services" || serviceDialog.visible
        sourceComponent: DialogBackdropBlur {
            id: serviceBackdrop
            opacity: serviceDialog.visible ? 1 : 0
            snapshotMode: true
            captureActive: serviceDialog.visible

            Connections {
                target: appViewModel
                function onEditingServicesChanged() { serviceBackdrop.invalidateSnapshot() }
                function onPrivacyModeChanged() { serviceBackdrop.invalidateSnapshot() }
                function onLoadingServiceCardIdChanged() { serviceBackdrop.invalidateSnapshot() }
            }
            Connections {
                target: appViewModel.services
                function onDataChanged() { serviceBackdrop.invalidateSnapshot() }
                function onModelReset() { serviceBackdrop.invalidateSnapshot() }
                function onRowsInserted() { serviceBackdrop.invalidateSnapshot() }
                function onRowsRemoved() { serviceBackdrop.invalidateSnapshot() }
                function onRowsMoved() { serviceBackdrop.invalidateSnapshot() }
            }
            Connections {
                target: servicePage
                function onContentYChanged() { serviceBackdrop.invalidateSnapshot() }
                function onCardWidthChanged() { serviceBackdrop.invalidateSnapshot() }
            }
        }
    }

    component DialogBackdropBlur: Item {
        id: backdropBlur
        // Light mode needs a much softer dim; the full-strength black wash that
        // reads well over a dark page turns a light page muddy.
        property real dimOpacity: darkTheme ? 0.35 : 0.16
        property bool snapshotMode: false
        property bool captureActive: false
        property bool snapshotDirty: true

        function refreshSnapshot() {
            if (snapshotMode && captureActive && snapshotDirty) {
                snapshotDirty = false
                toolbarSource.scheduleUpdate()
                pageSource.scheduleUpdate()
            }
        }

        function invalidateSnapshot() {
            snapshotDirty = true
            refreshSnapshot()
        }

        onCaptureActiveChanged: {
            if (captureActive) {
                snapshotExpiry.stop()
                refreshSnapshot()
            } else {
                snapshotExpiry.restart()
            }
        }
        onWidthChanged: invalidateSnapshot()
        onHeightChanged: invalidateSnapshot()
        Timer {
            id: snapshotExpiry
            interval: 2000
            onTriggered: backdropBlur.invalidateSnapshot()
        }
        Connections {
            target: windowHeader
            function onHeightChanged() { backdropBlur.invalidateSnapshot() }
        }
        Connections {
            target: root
            function onDarkThemeChanged() { backdropBlur.invalidateSnapshot() }
        }

        MultiEffect {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: windowHeader.height
            visible: height > 0
            source: ShaderEffectSource {
                id: toolbarSource
                // Property-owned Items need an explicit visual parent so Qt
                // balances their scene/window references during popup teardown.
                parent: backdropBlur
                visible: false
                sourceItem: backdropBlur.visible ? windowHeader : null
                live: !backdropBlur.snapshotMode
                hideSource: false
            }
            autoPaddingEnabled: false
            blurEnabled: true
            blurMax: 64
            blur: 1.0
            blurMultiplier: 0.8
            brightness: darkTheme ? -0.3 : -0.1
            saturation: darkTheme ? -0.15 : -0.05
        }

        MultiEffect {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.top: parent.top
            anchors.topMargin: windowHeader.height
            source: ShaderEffectSource {
                id: pageSource
                parent: backdropBlur
                visible: false
                sourceItem: backdropBlur.visible ? mainPageRoot : null
                live: !backdropBlur.snapshotMode
                hideSource: false
            }
            autoPaddingEnabled: false
            blurEnabled: true
            blurMax: 64
            blur: 1.0
            blurMultiplier: 0.8
            brightness: darkTheme ? -0.3 : -0.1
            saturation: darkTheme ? -0.15 : -0.05
        }

        Rectangle {
            anchors.fill: parent
            color: "#000000"
            opacity: dimOpacity
        }
    }

    component ModernSwitch: Switch {
        id: toggle
        spacing: text.length ? 10 : 0
        padding: 0
        implicitHeight: 32
        hoverEnabled: true
        opacity: enabled ? 1 : 0.55
        font.pixelSize: 14

        contentItem: Label {
            text: toggle.text
            color: theme.text
            verticalAlignment: Text.AlignVCenter
            leftPadding: toggle.indicator.width + toggle.spacing
            font: toggle.font
        }

        indicator: Rectangle {
            implicitWidth: 44
            implicitHeight: 24
            radius: 12
            x: 0
            y: parent.height / 2 - height / 2
            color: toggle.checked ? (toggle.hovered ? theme.actionHover : theme.mediaAccent)
                : darkTheme ? "#47474F" : "#C4C4CE"
            border.width: toggle.visualFocus ? 2 : 1
            border.color: toggle.visualFocus ? theme.text : root.withAlpha(theme.text, toggle.hovered ? 0.28 : 0.08)

            Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
            Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

            Rectangle {
                width: 18
                height: 18
                radius: 9
                anchors.verticalCenter: parent.verticalCenter
                x: 3 + toggle.visualPosition * (parent.width - width - 6)
                color: toggle.checked ? theme.mediaInk : "#ffffff"
                scale: toggle.pressed ? 0.9 : 1.0

                Behavior on x {
                    enabled: !toggle.pressed
                    NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                }
                Behavior on color { ColorAnimation { duration: 150 } }
                Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
            }
        }
    }

    component ServiceTypeIcon: Item {
        id: serviceIcon
        property string serviceType: ""
        // "mark" paints the brand glyph directly in its own colour on a transparent background, so
        // it can sit on a service tile and let the tile gradient show through its negative space.
        // "plate" (default) keeps the coloured badge used by headers, dialogs and side pages.
        property bool markMode: false
        property real glyphRatio: 0.66
        // Overridable so callers can force a specific glyph colour (e.g. white on a
        // filled chip); defaults to the brand-tinted mark / white-on-plate ramp.
        property color glyphColor: markMode
            ? (darkTheme ? Qt.lighter(accentColor, 1.18) : Qt.darker(accentColor, 1.06))
            : "#ffffff"
        readonly property string normalizedType: serviceType.toLowerCase()
        readonly property color accentColor: root.serviceAccentColor(serviceType)
        readonly property color voidColor: markMode ? "#ff000000" : accentColor
        readonly property real canvasBox: markMode
            ? Math.max(12, Math.round(Math.min(width, height) * glyphRatio))
            : 34

        implicitWidth: 54
        implicitHeight: 54

        // Mark mode erases the negative shapes instead of painting them, which keeps the glyph
        // readable on any background (tile gradients, hover states, the expansion surface).
        function beginVoid(context) {
            context.save()
            if (serviceIcon.markMode) {
                context.globalCompositeOperation = "destination-out"
            }
        }

        function endVoid(context) {
            context.restore()
        }

        Rectangle {
            visible: !serviceIcon.markMode
            x: 5
            y: 7
            width: parent.width - 10
            height: parent.height - 9
            radius: 14
            color: root.withAlpha(serviceIcon.accentColor, darkTheme ? 0.30 : 0.18)
        }

        Rectangle {
            id: serviceIconPlate
            anchors.fill: parent
            anchors.margins: serviceIcon.markMode ? 0 : 3
            radius: 14
            color: serviceIcon.markMode ? "transparent" : serviceIcon.accentColor
            clip: !serviceIcon.markMode

            Rectangle {
                visible: !serviceIcon.markMode
                anchors.fill: parent
                radius: parent.radius
                color: "transparent"
                gradient: Gradient {
                    orientation: Gradient.Vertical
                    GradientStop { position: 0.0; color: "#38ffffff" }
                    GradientStop { position: 0.55; color: "#08ffffff" }
                    GradientStop { position: 1.0; color: "#18000000" }
                }
            }

            Canvas {
                id: serviceIconCanvas
                anchors.centerIn: parent
                width: serviceIcon.canvasBox
                height: serviceIcon.canvasBox
                antialiasing: true

                function roundedRectPath(context, x, y, width, height, radius) {
                    context.beginPath()
                    context.moveTo(x + radius, y)
                    context.lineTo(x + width - radius, y)
                    context.quadraticCurveTo(x + width, y, x + width, y + radius)
                    context.lineTo(x + width, y + height - radius)
                    context.quadraticCurveTo(x + width, y + height, x + width - radius, y + height)
                    context.lineTo(x + radius, y + height)
                    context.quadraticCurveTo(x, y + height, x, y + height - radius)
                    context.lineTo(x, y + radius)
                    context.quadraticCurveTo(x, y, x + radius, y)
                    context.closePath()
                }

                onPaint: {
                    var context = getContext("2d")
                    var glyph = serviceIcon.glyphColor
                    var knockout = serviceIcon.voidColor
                    context.setTransform(1, 0, 0, 1, 0, 0)
                    context.clearRect(0, 0, width, height)
                    // Every glyph below is authored inside a 34x34 box and scaled to the canvas.
                    context.save()
                    context.scale(width / 34, height / 34)
                    context.lineCap = "round"
                    context.lineJoin = "round"

                    if (serviceIcon.normalizedType === "emby") {
                        context.save()
                        context.translate(17, 17)
                        context.rotate(Math.PI / 4)
                        context.strokeStyle = glyph
                        context.lineWidth = 2.4
                        context.strokeRect(-9.5, -9.5, 19, 19)
                        context.restore()

                        context.fillStyle = glyph
                        context.beginPath()
                        context.moveTo(14, 11)
                        context.lineTo(14, 23)
                        context.lineTo(23, 17)
                        context.closePath()
                        context.fill()
                    } else if (serviceIcon.normalizedType === "jellyfin") {
                        context.fillStyle = glyph
                        context.beginPath()
                        context.moveTo(17, 4)
                        context.lineTo(31, 29)
                        context.lineTo(3, 29)
                        context.closePath()
                        context.fill()

                        serviceIcon.beginVoid(context)
                        context.fillStyle = knockout
                        context.beginPath()
                        context.moveTo(17, 10)
                        context.lineTo(25.5, 25.5)
                        context.lineTo(8.5, 25.5)
                        context.closePath()
                        context.fill()
                        serviceIcon.endVoid(context)

                        context.fillStyle = glyph
                        context.beginPath()
                        context.moveTo(17, 14)
                        context.lineTo(22.5, 24)
                        context.lineTo(11.5, 24)
                        context.closePath()
                        context.fill()
                    } else if (serviceIcon.normalizedType === "navidrome") {
                        context.fillStyle = glyph
                        context.beginPath()
                        context.moveTo(10, 7)
                        context.lineTo(28, 3)
                        context.lineTo(28, 22)
                        context.lineTo(25, 22)
                        context.lineTo(25, 10)
                        context.lineTo(13, 13)
                        context.lineTo(13, 25)
                        context.lineTo(10, 25)
                        context.closePath()
                        context.fill()
                        context.beginPath()
                        context.ellipse(3, 21, 10, 9)
                        context.ellipse(18, 18, 10, 9)
                        context.fill()
                    } else if (serviceIcon.normalizedType === "webdav") {
                        context.fillStyle = glyph
                        context.beginPath()
                        context.moveTo(8, 26)
                        context.bezierCurveTo(4.5, 26, 3, 23.5, 3, 20.5)
                        context.bezierCurveTo(3, 17, 5.5, 14.5, 9, 14.2)
                        context.bezierCurveTo(10.6, 9.5, 15.2, 7.8, 19.2, 10.4)
                        context.bezierCurveTo(21.2, 11.7, 22.3, 13.5, 22.6, 15.5)
                        context.bezierCurveTo(27.5, 14.7, 31, 17.5, 31, 21.5)
                        context.bezierCurveTo(31, 24.3, 28.8, 26, 25.5, 26)
                        context.closePath()
                        context.fill()

                        serviceIcon.beginVoid(context)
                        context.fillStyle = knockout
                        context.font = "bold 8px sans-serif"
                        context.textAlign = "center"
                        context.textBaseline = "middle"
                        context.fillText("DAV", 17, 21)
                        serviceIcon.endVoid(context)
                    } else if (serviceIcon.normalizedType === "iptv") {
                        context.strokeStyle = glyph
                        context.lineWidth = 2.3
                        context.beginPath()
                        context.moveTo(17, 8)
                        context.lineTo(12, 3.5)
                        context.moveTo(17, 8)
                        context.lineTo(22, 3.5)
                        context.stroke()

                        roundedRectPath(context, 4, 8, 26, 21, 5)
                        context.stroke()

                        context.fillStyle = "#ffffff"
                        context.beginPath()
                        context.moveTo(14, 13)
                        context.lineTo(14, 24)
                        context.lineTo(22, 18.5)
                        context.closePath()
                        context.fill()
                    } else if (serviceIcon.normalizedType === "link") {
                        context.save()
                        context.translate(17, 17)
                        context.rotate(-Math.PI / 4)
                        context.strokeStyle = glyph
                        context.lineWidth = 2.6
                        roundedRectPath(context, -13, -5, 16, 10, 5)
                        context.stroke()
                        roundedRectPath(context, -3, -5, 16, 10, 5)
                        context.stroke()
                        context.restore()
                    } else if (serviceIcon.normalizedType === "history"
                               || serviceIcon.normalizedType === "globalhistory") {
                        context.strokeStyle = glyph
                        context.fillStyle = glyph
                        context.lineWidth = 2.4
                        context.beginPath()
                        context.arc(17, 17, 10.5, -Math.PI * 0.15, Math.PI * 1.55)
                        context.stroke()
                        context.beginPath()
                        context.moveTo(6.2, 10.2)
                        context.lineTo(5.4, 17.1)
                        context.lineTo(11.8, 14.6)
                        context.closePath()
                        context.fill()
                        context.beginPath()
                        context.moveTo(17, 10.5)
                        context.lineTo(17, 17)
                        context.lineTo(22.2, 20.1)
                        context.stroke()
                    } else if (serviceIcon.normalizedType === "restore") {
                        const radius = 12
                        const arrowAngle = Math.PI * 1.15
                        const arrowX = 17 + radius * Math.cos(arrowAngle)
                        const arrowY = 17 + radius * Math.sin(arrowAngle)
                        context.strokeStyle = glyph
                        context.fillStyle = glyph
                        context.lineWidth = 2.5
                        context.beginPath()
                        context.arc(17, 17, radius, Math.PI * 0.88, arrowAngle, true)
                        context.moveTo(arrowX, arrowY - 6.5)
                        context.lineTo(arrowX, arrowY)
                        context.lineTo(arrowX + 6.5, arrowY)
                        context.stroke()
                        context.beginPath()
                        context.moveTo(15, 12)
                        context.lineTo(15, 22)
                        context.lineTo(23, 17)
                        context.closePath()
                        context.fill()
                    } else if (serviceIcon.normalizedType === "m3u8s") {
                        context.strokeStyle = glyph
                        context.fillStyle = glyph
                        context.lineWidth = 2.1
                        roundedRectPath(context, 3.5, 7, 27, 20, 4)
                        context.stroke()
                        context.beginPath()
                        context.moveTo(8.5, 7)
                        context.lineTo(8.5, 27)
                        context.moveTo(25.5, 7)
                        context.lineTo(25.5, 27)
                        context.stroke()
                        for (var frameIndex = 0; frameIndex < 3; ++frameIndex) {
                            var frameY = 10 + frameIndex * 6.5
                            context.fillRect(5.5, frameY, 1.8, 2.5)
                            context.fillRect(26.7, frameY, 1.8, 2.5)
                        }
                        serviceIcon.beginVoid(context)
                        context.fillStyle = knockout
                        roundedRectPath(context, 12, 16, 10, 8, 2)
                        context.fill()
                        serviceIcon.endVoid(context)
                        context.strokeStyle = glyph
                        context.lineWidth = 1.8
                        context.beginPath()
                        context.arc(17, 16, 3.2, Math.PI, 0)
                        context.stroke()
                        context.fillStyle = glyph
                        context.beginPath()
                        context.arc(17, 20, 1.2, 0, Math.PI * 2)
                        context.fill()
                    } else if (serviceIcon.normalizedType === "local") {
                        context.fillStyle = glyph
                        context.beginPath()
                        context.moveTo(4, 10)
                        context.lineTo(13, 10)
                        context.lineTo(16, 14)
                        context.lineTo(30, 14)
                        context.lineTo(30, 28)
                        context.lineTo(4, 28)
                        context.closePath()
                        context.fill()

                        serviceIcon.beginVoid(context)
                        context.fillStyle = knockout
                        context.beginPath()
                        context.moveTo(15, 17)
                        context.lineTo(15, 25)
                        context.lineTo(22, 21)
                        context.closePath()
                        context.fill()
                        serviceIcon.endVoid(context)
                    } else {
                        context.strokeStyle = glyph
                        context.fillStyle = glyph
                        context.lineWidth = 2.2
                        context.beginPath()
                        context.moveTo(10, 12)
                        context.lineTo(24, 8)
                        context.lineTo(26, 23)
                        context.lineTo(12, 26)
                        context.closePath()
                        context.stroke()
                        for (var index = 0; index < 4; ++index) {
                            var nodeX = index === 0 ? 10 : index === 1 ? 24 : index === 2 ? 26 : 12
                            var nodeY = index === 0 ? 12 : index === 1 ? 8 : index === 2 ? 23 : 26
                            context.beginPath()
                            context.arc(nodeX, nodeY, 3, 0, Math.PI * 2)
                            context.fill()
                        }
                    }

                    context.restore()
                }

                Component.onCompleted: requestPaint()
            }
        }

        onServiceTypeChanged: serviceIconCanvas.requestPaint()
        onMarkModeChanged: serviceIconCanvas.requestPaint()
        onGlyphColorChanged: serviceIconCanvas.requestPaint()
        onCanvasBoxChanged: serviceIconCanvas.requestPaint()
    }

    component ServiceStatusChip: Rectangle {
        id: statusChip
        property string text: ""
        property color accentColor: theme.subtle

        implicitWidth: statusContent.implicitWidth + 18
        implicitHeight: 26
        radius: height / 2
        color: root.withAlpha(accentColor, darkTheme ? 0.14 : 0.09)
        border.width: 0

        RowLayout {
            id: statusContent
            anchors.fill: parent
            anchors.leftMargin: 9
            anchors.rightMargin: 9
            spacing: 6

            Rectangle {
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                radius: 3
                color: statusChip.accentColor
            }

            Label {
                Layout.fillWidth: true
                text: statusChip.text
                color: theme.text
                font.pixelSize: 11
                font.bold: true
                elide: Text.ElideRight
            }
        }
    }

    component ServiceCard: Rectangle {
        id: card
        signal activated(var sourceCard)
        signal editRequested()
        signal deleteRequested()
        signal dragStarted()
        signal dragEnded()
        signal droppedOn(int toRow)
        property bool editing: false
        property string serviceName: ""
        property string serviceType: ""
        property string username: ""
        property string host: ""
        property bool autoLogin: true
        property bool hasSession: false
        property bool privateMode: false
        property bool loading: false
        property string leadingStatusText: autoLogin ? t("status.autoLogin") : t("status.passwordRequired")
        property color leadingStatusColor: autoLogin ? theme.success : theme.warning
        property string trailingStatusText: serviceType === "Navidrome" ? t("music.library")
            : hasSession ? t("status.ready") : t("status.noSession")
        property color trailingStatusColor: serviceType === "Navidrome" ? root.serviceAccentColor(serviceType)
            : hasSession ? theme.primary : theme.subtle
        property int dragIndex: -1
        property real dragStartX: 0
        property real dragStartY: 0
        property int hoverColumn: 0
        property int hoverColumnCount: 1
        readonly property color accentColor: root.serviceAccentColor(serviceType)

        // Wallet-card look: every measurement is a ratio of the tile itself, so the layout keeps the
        // reference proportions at any column count.  Title sits top-left, the brand emblem glows in
        // the tinted top-right corner, and the two status marks live in the bottom corners.
        readonly property bool emphasized: cardMouse.containsMouse || dropArea.containsDrag
        readonly property color tileColor: theme.elevated
        readonly property real tileRadius: Math.round(Math.min(24, Math.max(14, width * 0.075)))
        readonly property real contentMargin: Math.round(Math.min(26, Math.max(12, width * 0.07)))
        readonly property real emblemSize: Math.round(Math.min(62, Math.max(26, width * 0.155)))
        readonly property real emblemTop: Math.round(height * 0.09)
        readonly property real emblemCenterX: width - contentMargin - emblemSize / 2
        readonly property real emblemCenterY: emblemTop + emblemSize / 2
        readonly property real titlePixelSize: Math.round(Math.min(20, Math.max(13, height * 0.115)))
        readonly property string metaText: {
            var parts = []
            if (username.length > 0) {
                parts.push(username)
            }
            if (host.length > 0) {
                parts.push(host)
            }
            return parts.join("  ·  ")
        }

        radius: tileRadius
        color: tileColor
        border.color: dropArea.containsDrag ? theme.primary
            : loading ? root.withAlpha(accentColor, 0.85)
            : emphasized ? root.withAlpha(accentColor, 0.55)
            : theme.border
        border.width: dropArea.containsDrag ? 2 : 1
        scale: cardMouse.drag.active ? 0.97
            : loading ? 1.004
            : (emphasized && !editing ? 1.025 : 1.0)
        opacity: cardMouse.drag.active ? 0.94 : 1.0
        z: cardMouse.drag.active ? 10 : 0
        Drag.active: cardMouse.drag.active && editing
        Drag.source: card
        Drag.hotSpot.x: width / 2
        Drag.hotSpot.y: height / 2

        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowBlur: card.emphasized ? 1.0 : 0.7
            shadowOpacity: card.emphasized ? 0.26 : (darkTheme ? 0.14 : 0.07)
            shadowVerticalOffset: card.emphasized ? 8 : 4
            shadowHorizontalOffset: 0
            shadowColor: "#000000"
        }

        Behavior on color { ColorAnimation { duration: 250; easing.type: Easing.OutCubic } }
        Behavior on border.color { ColorAnimation { duration: 250; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: 120 } }
        // Edge cards grow inward. All cards grow downward so the page clip
        // does not cut off their top edge during the hover animation.
        transformOrigin: hoverColumn === 0 ? Item.TopLeft
            : hoverColumn === hoverColumnCount - 1 ? Item.TopRight : Item.Top

        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

        function beginDrag() {
            dragStartX = x
            dragStartY = y
            dragStarted()
        }

        function finishDrag() {
            Drag.drop()
            dragEnded()
            x = dragStartX
            y = dragStartY
        }

        DropArea {
            id: dropArea
            anchors.fill: parent
            enabled: editing
            onDropped: card.droppedOn(card.dragIndex)
        }

        MouseArea {
            id: cardMouse
            anchors.fill: parent
            // A service activation uses the same GUI thread as page/model
            // updates.  Prevent a second card click from queueing competing
            // work while the first transition is in flight.
            enabled: !card.loading && !appViewModel.loading
            hoverEnabled: true
            drag.target: editing ? card : null
            drag.axis: Drag.XAndYAxis
            onPressed: if (editing) card.beginDrag()
            onReleased: {
                if (editing) {
                    card.finishDrag()
                }
            }
            onCanceled: if (editing) card.finishDrag()
            onClicked: if (!editing) card.activated(card)
        }

        // Brand sheen: neutral at the left edge, brand-tinted where the emblem sits.
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: card.tileRadius - 1
            color: "transparent"
            opacity: card.emphasized || card.loading ? 1 : 0.7

            Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop {
                    position: 0.0
                    color: root.withAlpha(card.accentColor, 0.0)
                }
                GradientStop {
                    position: 0.45
                    color: root.withAlpha(card.accentColor, darkTheme ? 0.05 : 0.03)
                }
                GradientStop {
                    position: 1.0
                    color: root.withAlpha(card.accentColor, darkTheme ? 0.22 : 0.13)
                }
            }
        }

        // Light pool under the emblem: in the reference the mark does not sit on the card, it lights
        // the card.  The gradient is painted inside a rounded-rect clip, so the halo can never bleed
        // past the tile corner or into the grid gutter.
        Canvas {
            id: emblemHalo
            property color accent: card.accentColor
            property bool nightMode: darkTheme
            property real centerX: card.emblemCenterX
            property real centerY: card.emblemCenterY
            property real markSize: card.emblemSize
            anchors.fill: parent

            function roundRect(context, x, y, w, h, r) {
                context.beginPath()
                context.moveTo(x + r, y)
                context.lineTo(x + w - r, y)
                context.quadraticCurveTo(x + w, y, x + w, y + r)
                context.lineTo(x + w, y + h - r)
                context.quadraticCurveTo(x + w, y + h, x + w - r, y + h)
                context.lineTo(x + r, y + h)
                context.quadraticCurveTo(x, y + h, x, y + h - r)
                context.lineTo(x, y + r)
                context.quadraticCurveTo(x, y, x + r, y)
                context.closePath()
            }

            function paintHalo(context) {
                var core = Math.max(5, markSize * 0.55)
                var spread = core + Math.max(card.width, card.height) * 0.55
                var pool = context.createRadialGradient(centerX, centerY, core,
                    centerX, centerY, spread)
                pool.addColorStop(0.0, root.withAlpha(accent, nightMode ? 0.34 : 0.20))
                pool.addColorStop(0.4, root.withAlpha(accent, nightMode ? 0.13 : 0.07))
                pool.addColorStop(1.0, root.withAlpha(accent, 0.0))
                context.fillStyle = pool
                context.fillRect(0, 0, width, height)

                var hot = context.createRadialGradient(centerX, centerY, 0,
                    centerX, centerY, core * 1.9)
                hot.addColorStop(0.0, root.withAlpha(accent, nightMode ? 0.52 : 0.30))
                hot.addColorStop(0.6, root.withAlpha(accent, nightMode ? 0.22 : 0.12))
                hot.addColorStop(1.0, root.withAlpha(accent, 0.0))
                context.fillStyle = hot
                context.fillRect(0, 0, width, height)
            }

            onPaint: {
                var context = getContext("2d")
                context.setTransform(1, 0, 0, 1, 0, 0)
                context.clearRect(0, 0, width, height)
                context.save()
                roundRect(context, 1, 1, width - 2, height - 2, Math.max(1, card.tileRadius - 1))
                context.clip()
                paintHalo(context)
                context.restore()
            }

            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onAccentChanged: requestPaint()
            onNightModeChanged: requestPaint()
            onCenterXChanged: requestPaint()
            onCenterYChanged: requestPaint()
            onMarkSizeChanged: requestPaint()
        }

        ServiceCardSheen {
            id: cardSheen
            anchors.fill: parent
            opacity: 0
            cornerRadius: Math.max(1, card.tileRadius - 1)
            peakOpacity: darkTheme ? 0.16 : 0.20

            SequentialAnimation {
                id: sheenSweep
                NumberAnimation {
                    target: cardSheen
                    property: "opacity"
                    to: 1
                    duration: 60
                }
                NumberAnimation {
                    target: cardSheen
                    property: "sweepPosition"
                    from: -1
                    to: 1
                    duration: 640
                    easing.type: Easing.InOutQuad
                }
                NumberAnimation {
                    target: cardSheen
                    property: "opacity"
                    to: 0
                    duration: 120
                }
            }

            // Debounce: the sweep only fires after the pointer has rested on
            // the card for 300ms, so skimming across the grid does not light
            // up every tile on the way.
            Timer {
                id: sheenDebounce
                interval: 300
                onTriggered: sheenSweep.restart()
            }

            Connections {
                target: cardMouse
                function onEntered() {
                    if (!card.editing && !cardMouse.drag.active) {
                        sheenDebounce.restart()
                    }
                }
                function onExited() {
                    sheenDebounce.stop()
                }
            }
        }

        // Lower falloff, so the tile reads as a solid object instead of a flat swatch.
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: card.tileRadius - 1
            color: "transparent"
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: "#00000000" }
                GradientStop { position: 0.5; color: darkTheme ? "#14000000" : "#00000000" }
                GradientStop { position: 1.0; color: darkTheme ? "#33000000" : "#08000000" }
            }
        }

        ServiceTypeIcon {
            id: cardEmblem
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: card.emblemTop
            anchors.rightMargin: card.contentMargin
            width: card.emblemSize
            height: card.emblemSize
            markMode: true
            glyphRatio: 0.9
            serviceType: card.serviceType
            scale: card.emphasized ? 1.06 : 1.0

            Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        }

        ColumnLayout {
            id: cardTitleBlock
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.right: cardEmblem.left
            anchors.leftMargin: card.contentMargin
            anchors.rightMargin: 10
            anchors.topMargin: Math.round(card.height * 0.10)
            spacing: 3

            Label {
                Layout.fillWidth: true
                text: card.serviceName
                color: theme.text
                font.pixelSize: card.titlePixelSize
                font.bold: true
                elide: Text.ElideRight
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 15
                spacing: 6
                visible: card.metaText.length > 0 || card.privateMode

                Rectangle {
                    visible: card.privateMode
                    Layout.preferredWidth: privateModeLabel.implicitWidth + 12
                    Layout.preferredHeight: 17
                    radius: 5
                    color: root.withAlpha(theme.primary, darkTheme ? 0.24 : 0.12)
                    border.color: root.withAlpha(theme.primary, 0.45)

                    Label {
                        id: privateModeLabel
                        anchors.centerIn: parent
                        text: t("history.privateBadge")
                        color: theme.primary
                        font.pixelSize: 9
                        font.bold: true
                    }
                }

                MutedText {
                    Layout.fillWidth: true
                    text: card.metaText
                    color: card.emphasized ? theme.text : theme.muted
                    font.pixelSize: card.width >= 260 ? 12 : 11
                    elide: Text.ElideMiddle

                    Behavior on color { ColorAnimation { duration: 150 } }
                }
            }
        }

        RowLayout {
            id: serviceStatusRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: card.contentMargin
            anchors.rightMargin: card.contentMargin
            anchors.bottomMargin: Math.round(card.height * 0.1)
            spacing: 6

            ServiceStatusChip {
                Layout.maximumWidth: serviceStatusRow.width * 0.42
                text: card.leadingStatusText
                accentColor: card.leadingStatusColor
            }

            Item { Layout.fillWidth: true }

            ServiceStatusChip {
                visible: !card.editing
                Layout.maximumWidth: serviceStatusRow.width * 0.42
                text: card.trailingStatusText
                accentColor: card.trailingStatusColor
            }

            RowLayout {
                spacing: 6
                visible: card.editing

                IconButton {
                    implicitWidth: 30
                    implicitHeight: 30
                    text: "✎"
                    onClicked: editRequested()
                }

                IconButton {
                    implicitWidth: 30
                    implicitHeight: 30
                    text: "×"
                    onClicked: deleteRequested()
                }
            }
        }

        Rectangle {
            id: cardLoadingLayer
            anchors.fill: parent
            anchors.margins: 1
            visible: card.loading || opacity > 0
            opacity: card.loading ? 1 : 0
            z: 2
            radius: card.tileRadius - 1
            color: root.withAlpha(card.tileColor, darkTheme ? 0.72 : 0.66)

            Behavior on opacity {
                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
            }

            Rectangle {
                anchors.centerIn: parent
                width: loadingStatusRow.implicitWidth + 26
                height: 44
                radius: Math.min(10, card.tileRadius - 4)
                color: darkTheme ? "#e61d232b" : "#f2ffffff"
                border.color: root.withAlpha(card.accentColor, 0.42)

                Row {
                    id: loadingStatusRow
                    anchors.centerIn: parent
                    spacing: 10

                    ThumbnailLoadingIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        running: card.loading
                        iconSize: 28
                        accentColor: card.accentColor
                        backgroundVisible: false
                    }

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: t("status.openingService")
                        color: theme.text
                        font.pixelSize: 13
                        font.bold: true
                    }
                }
            }

            Item {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                height: 3
                clip: true

                Rectangle {
                    width: Math.max(56, parent.width * 0.32)
                    height: parent.height
                    radius: height / 2
                    color: card.accentColor

                    NumberAnimation on x {
                        running: card.loading
                        from: -Math.max(56, card.width * 0.32)
                        to: card.width
                        duration: 920
                        loops: Animation.Infinite
                        easing.type: Easing.InOutCubic
                    }
                }
            }
        }
    }

    component TraditionalMediaHome: Item {
        id: traditionalHome
        property bool showInitialLoading: appViewModel.homeLoading
            && appViewModel.continueItems.count === 0
            && appViewModel.libraries.count === 0

        Flickable {
            id: traditionalHomeFlick
            anchors.fill: parent
            contentWidth: width
            contentHeight: traditionalHomeColumn.implicitHeight
            clip: true
            opacity: traditionalHome.showInitialLoading ? 0.24 : 1
            boundsBehavior: Flickable.StopAtBounds

            Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            ColumnLayout {
                id: traditionalHomeColumn
                width: traditionalHomeFlick.width
                spacing: 28

                SectionHeader {
                    title: t("section.continueWatching")
                    subtitle: t("section.continueSubtitle")
                }

                Item {
                    id: traditionalContinueRail
                    Layout.fillWidth: true
                    Layout.preferredHeight: appViewModel.continueItems.count > 0 ? 316 : 72

                    function maxContentX() {
                        return Math.max(0, traditionalContinueList.contentWidth
                            - traditionalContinueList.width)
                    }

                    function scrollBy(delta) {
                        traditionalContinueList.contentX = Math.max(0,
                            Math.min(maxContentX(), traditionalContinueList.contentX + delta))
                    }

                    RowLayout {
                        anchors.fill: parent
                        visible: appViewModel.continueItems.count > 0
                        spacing: 10

                        IconButton {
                            visible: appViewModel.serviceType !== "Emby"
                            text: "‹"
                            enabled: traditionalContinueList.contentX > 1
                            onClicked: traditionalContinueRail.scrollBy(
                                -Math.max(360, traditionalContinueList.width * 0.82))
                        }

                        ListView {
                            id: traditionalContinueList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            orientation: ListView.Horizontal
                            boundsBehavior: Flickable.StopAtBounds
                            spacing: 14
                            model: appViewModel.continueItems
                            cacheBuffer: 344
                            reuseItems: true

                            delegate: TraditionalContinueWatchingCard {
                                id: traditionalRailCard
                                width: 172
                                height: 306
                                title: model.name.length > 0 ? model.name : model.seriesName
                                metadata: model.itemType === "Episode" && model.seriesName.length > 0
                                    ? model.seriesName + (appViewModel.formatSeasonEpisode(
                                        model.parentIndexNumber, model.indexNumber).length > 0
                                        ? " · " + appViewModel.formatSeasonEpisode(
                                            model.parentIndexNumber, model.indexNumber) : "")
                                    : appViewModel.formatSeasonEpisode(
                                        model.parentIndexNumber, model.indexNumber)
                                progressText: appViewModel.formatContinueProgress(model.playedPercentage)
                                imageUrl: model.continueImageUrl
                                progress: model.playedPercentage
                                onActivated: root.openMediaCardFromCard(
                                    traditionalRailCard.posterItem, model.name, "",
                                    function() { appViewModel.openContinueItem(index) })
                            }

                            WheelHandler {
                                onWheel: function(event) {
                                    var delta = event.angleDelta.y !== 0
                                        ? -event.angleDelta.y : -event.angleDelta.x
                                    if (delta !== 0) {
                                        traditionalContinueRail.scrollBy(delta)
                                        event.accepted = true
                                    }
                                }
                            }
                        }

                        IconButton {
                            visible: appViewModel.serviceType !== "Emby"
                            text: "›"
                            enabled: traditionalContinueList.contentX
                                < traditionalContinueRail.maxContentX() - 1
                            onClicked: traditionalContinueRail.scrollBy(
                                Math.max(360, traditionalContinueList.width * 0.82))
                        }
                    }

                    MutedText {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        visible: appViewModel.continueItems.count === 0
                            && !traditionalHome.showInitialLoading
                        text: t("section.noProgress")
                    }
                }

                SectionHeader {
                    title: t("section.libraries")
                    subtitle: t("section.librariesSubtitle")
                }

                GridView {
                    id: traditionalLibraryGrid
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(260,
                        Math.ceil(count / Math.max(1, Math.floor(width / 214))) * 230)
                    clip: true
                    interactive: false
                    model: appViewModel.libraries
                    cellWidth: Math.max(190, width / Math.max(1, Math.floor(width / 214)))
                    cellHeight: 230
                    cacheBuffer: cellHeight * 4
                    reuseItems: true
                    pixelAligned: true

                    delegate: TraditionalLibraryCard {
                        width: traditionalLibraryGrid.cellWidth - 16
                        height: 210
                        name: model.name
                        subtitle: model.collectionType.length > 0
                            ? model.collectionType : model.itemType
                        imageUrl: model.imageUrl
                        onActivated: appViewModel.openLibrary(index)
                    }
                }
            }
        }

        PageLoadingPanel {
            anchors.centerIn: parent
            visible: traditionalHome.showInitialLoading
            title: t("loading.home")
            subtitle: t("loading.homeHint")
        }
    }

    component TraditionalLibraryCard: Rectangle {
        id: traditionalLibraryCard
        signal activated()
        property string name: ""
        property string subtitle: ""
        property string imageUrl: ""

        radius: theme.panelRadius
        color: traditionalLibraryMouse.containsMouse ? theme.elevatedHover : theme.elevated
        border.color: traditionalLibraryMouse.containsMouse ? theme.primary : theme.border
        Behavior on border.color { ColorAnimation { duration: 140 } }

        MouseArea {
            id: traditionalLibraryMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: traditionalLibraryCard.activated()
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10

            PosterImage {
                Layout.fillWidth: true
                Layout.preferredHeight: 126
                highlighted: traditionalLibraryMouse.containsMouse
                imageUrl: traditionalLibraryCard.imageUrl
                fallbackText: traditionalLibraryCard.name.length > 0
                    ? traditionalLibraryCard.name[0] : "?"
            }

            Label {
                Layout.fillWidth: true
                text: traditionalLibraryCard.name
                color: theme.text
                font.pixelSize: 15
                font.bold: true
                elide: Text.ElideRight
            }

            MutedText {
                Layout.fillWidth: true
                text: traditionalLibraryCard.subtitle
                elide: Text.ElideRight
            }
        }
    }

    component TraditionalContinueWatchingCard: Rectangle {
        id: traditionalContinueCard
        signal activated()
        property alias posterItem: traditionalContinuePoster
        property string title: ""
        property string metadata: ""
        property string progressText: ""
        property string imageUrl: ""
        property real progress: 0

        radius: theme.panelRadius
        color: traditionalContinueMouse.containsMouse ? theme.elevatedHover : theme.elevated
        border.color: traditionalContinueMouse.containsMouse ? theme.primary : theme.border
        Behavior on border.color { ColorAnimation { duration: 140 } }
        clip: true
        scale: traditionalContinueMouse.pressed ? 0.985 : 1

        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

        MouseArea {
            id: traditionalContinueMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: traditionalContinueCard.activated()
        }

        PosterImage {
            id: traditionalContinuePoster
            anchors.fill: parent
            highlighted: traditionalContinueMouse.containsMouse
            radius: traditionalContinueCard.radius
            imageUrl: traditionalContinueCard.imageUrl
            fallbackText: traditionalContinueCard.title.length > 0
                ? traditionalContinueCard.title[0] : "?"
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: Math.min(parent.height * 0.64, 174)
            radius: traditionalContinueCard.radius
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: 0.34; color: "#a3000000" }
                GradientStop { position: 1; color: "#e8000000" }
            }
        }

        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 12
            spacing: 4

            Label {
                Layout.fillWidth: true
                text: traditionalContinueCard.title
                color: "#ffffff"
                font.pixelSize: 14
                font.bold: true
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                style: Text.Raised
                styleColor: "#cc000000"
            }

            Label {
                Layout.fillWidth: true
                visible: traditionalContinueCard.metadata.length > 0
                text: traditionalContinueCard.metadata
                color: "#d8e1ee"
                font.pixelSize: 12
                elide: Text.ElideRight
                style: Text.Raised
                styleColor: "#bb000000"
            }

            Label {
                Layout.fillWidth: true
                text: traditionalContinueCard.progressText
                color: "#c0cada"
                font.pixelSize: 12
                elide: Text.ElideRight
                style: Text.Raised
                styleColor: "#bb000000"
            }

            WatchProgress {
                Layout.fillWidth: true
                percentage: traditionalContinueCard.progress
            }
        }
    }

    component WatchProgress: Rectangle {
        property real percentage: 0
        visible: percentage > 0
        implicitHeight: 4
        radius: 2
        color: "#70FFFFFF"
        border.width: 1
        border.color: "#30000000"

        Rectangle {
            width: parent.width * Math.min(100, Math.max(0, parent.percentage)) / 100
            height: parent.height
            radius: parent.radius
            color: theme.mediaAccent
        }
    }

    component LibraryCard: Rectangle {
        id: libraryCard
        signal activated()
        property string name: ""
        property string imageUrl: ""
        property int itemCount: 0

        radius: 12
        color: "transparent"
        border.width: 0
        // Lift toward the viewer like tvOS; the rail leaves room below.
        transformOrigin: Item.Top
        scale: mouse.containsMouse ? 1.02 : 1
        z: mouse.containsMouse ? 1 : 0

        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: activated()
        }

        PosterImage {
            id: libraryCover
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: Math.max(0, parent.height - 36)
            radius: 12
            imageUrl: libraryCard.imageUrl
            fallbackText: libraryCard.name.length > 0 ? libraryCard.name[0] : "?"
            highlighted: mouse.containsMouse
        }

        Rectangle {
            anchors.right: libraryCover.right
            anchors.top: libraryCover.top
            anchors.margins: 9
            visible: libraryCard.itemCount > 0
            width: Math.max(height, itemCountLabel.implicitWidth + 16)
            height: 24
            radius: height / 2
            color: "#99000000"
            border.width: 0

            Label {
                id: itemCountLabel
                anchors.centerIn: parent
                text: libraryCard.itemCount
                color: "#ffffff"
                font.pixelSize: 11
                font.bold: true
            }
        }

        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: libraryCover.bottom
            anchors.topMargin: 9
            text: libraryCard.name
            color: theme.text
            font.pixelSize: 15
            font.bold: true
            elide: Text.ElideRight
        }
    }

    component MediaPoster: Rectangle {
        id: mediaPoster
        signal activated()
        property string title: ""
        property string subtitle: ""
        property string imageUrl: ""
        property real progress: 0

        radius: 10
        color: "transparent"
        border.width: 0
        clip: false
        // The whole card lifts from its top edge: grid cells leave 14 px of
        // room, so the scaled poster and title never touch the next row.
        transformOrigin: Item.Top
        scale: posterMouse.containsMouse ? 1.04 : 1
        z: posterMouse.containsMouse ? 1 : 0

        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        MouseArea {
            id: posterMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: activated()
        }

        PosterImage {
            id: mediaPosterImage
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: Math.max(0, parent.height - 52)
            radius: 10
            imageUrl: mediaPoster.imageUrl
            fallbackText: mediaPoster.title.length > 0 ? mediaPoster.title[0] : "?"
            highlighted: posterMouse.containsMouse
        }

        WatchProgress {
            anchors.left: mediaPosterImage.left
            anchors.right: mediaPosterImage.right
            anchors.bottom: mediaPosterImage.bottom
            anchors.margins: 9
            percentage: mediaPoster.progress
        }

        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: mediaPosterImage.bottom
            anchors.topMargin: 7
            text: mediaPoster.title
            color: theme.text
            font.pixelSize: 14
            font.bold: true
            elide: Text.ElideRight
        }

        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            text: mediaPoster.subtitle
            color: theme.muted
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }

    component ContinueWatchingCard: Rectangle {
        id: continueCard
        signal activated()
        // Exposed so the click handler can source the expand-from-poster
        // transition (root.openMediaCardFromCard).
        property alias posterItem: continueImage
        property string title: ""
        property string seriesName: ""
        property string seasonEpisode: ""
        property string progressText: ""
        property string metadata: ""
        property string imageUrl: ""
        property string backdropUrl: ""
        property real progress: 0

        radius: 12
        color: "transparent"
        border.width: 0
        clip: false
        transformOrigin: Item.Top
        scale: cardMouse.containsMouse ? 1.02 : 1.0
        z: cardMouse.containsMouse ? 1 : 0

        Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        MouseArea {
            id: cardMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: activated()
        }

        PosterImage {
            id: continueImage
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: Math.max(0, parent.height - 52)
            radius: 12
            imageUrl: continueCard.backdropUrl.length > 0
                ? continueCard.backdropUrl : continueCard.imageUrl
            fallbackText: continueCard.title.length > 0 ? continueCard.title[0] : "?"
            highlighted: cardMouse.containsMouse
        }

        Rectangle {
            anchors.left: continueImage.left
            anchors.right: continueImage.right
            anchors.bottom: continueImage.bottom
            height: 48
            radius: continueImage.radius
            clip: true
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#00000000" }
                GradientStop { position: 0.28; color: "#73000000" }
                GradientStop { position: 1.0; color: "#e8000000" }
            }
        }

        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: continueImage.bottom
            anchors.topMargin: 7
            text: continueCard.seriesName || continueCard.title
            color: theme.text
            font.pixelSize: 15
            font.bold: true
            elide: Text.ElideRight
        }

        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            text: [continueCard.seasonEpisode, continueCard.seriesName && continueCard.title !== continueCard.seriesName
                ? continueCard.title : continueCard.metadata].filter(Boolean).join(" · ")
            color: theme.mediaMuted
            font.pixelSize: 12
            elide: Text.ElideRight
        }

        Label {
            anchors.right: continueImage.right
            anchors.bottom: continueImage.bottom
            anchors.rightMargin: 10
            anchors.bottomMargin: 16
            visible: continueCard.progress > 0
            text: continueCard.progressText
            color: "#ffffff"
            font.pixelSize: 11
            font.bold: true
            style: Text.Raised
            styleColor: "#cc000000"
        }

        WatchProgress {
            anchors.left: continueImage.left
            anchors.right: continueImage.right
            anchors.bottom: continueImage.bottom
            anchors.margins: 10
            percentage: continueCard.progress
        }
    }

    component PersonCard: Rectangle {
        id: personCard
        property string name: ""
        property string roleName: ""
        property string imageUrl: ""

        radius: 12
        color: personMouse.containsMouse ? root.withAlpha(theme.text, darkTheme ? 0.06 : 0.04) : "transparent"
        border.width: 0
        clip: true

        Behavior on color { ColorAnimation { duration: 140 } }

        MouseArea {
            id: personMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 8

            PosterImage {
                Layout.fillWidth: true
                Layout.preferredHeight: 142
                radius: 12
                imageUrl: personCard.imageUrl
                fallbackText: personCard.name.length > 0 ? personCard.name[0] : "?"
                highlighted: personMouse.containsMouse
            }

            Label {
                Layout.fillWidth: true
                text: personCard.name
                color: theme.text
                font.pixelSize: 13
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }

            MutedText {
                Layout.fillWidth: true
                text: personCard.roleName
                visible: personCard.roleName.length > 0
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }
        }
    }

    component SeasonPill: Rectangle {
        id: seasonPill
        signal activated()
        property string title: ""
        property bool selected: false

        // Selected = solid "inverted" pill (white on dark, black on light),
        // like the season switcher in the Apple TV app.
        radius: height / 2
        color: selected ? theme.text
            : root.withAlpha(theme.text, seasonMouse.containsMouse ? (darkTheme ? 0.16 : 0.09) : (darkTheme ? 0.08 : 0.05))
        border.width: 0

        Behavior on color { ColorAnimation { duration: 140 } }

        MouseArea {
            id: seasonMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: activated()
        }

        Label {
            id: seasonLabel
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            text: seasonPill.title
            color: seasonPill.selected ? theme.bg : theme.text
            font.pixelSize: 13
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    component EpisodeCard: Rectangle {
        id: episodeCard
        signal activated()
        property string title: ""
        property string subtitle: ""
        property string runtime: ""
        property string overview: ""
        property string imageUrl: ""
        property real progress: 0

        radius: 12
        color: episodeMouse.containsMouse ? root.withAlpha(theme.text, darkTheme ? 0.09 : 0.05) : "transparent"
        border.width: 0
        clip: true

        Behavior on color { ColorAnimation { duration: 140 } }

        MouseArea {
            id: episodeMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: activated()
        }

        RowLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 12

            PosterImage {
                Layout.preferredWidth: 112
                Layout.fillHeight: true
                radius: 8
                imageUrl: episodeCard.imageUrl
                fallbackText: episodeCard.title.length > 0 ? episodeCard.title[0] : "?"
                highlighted: episodeMouse.containsMouse

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    height: 3
                    radius: 1.5
                    color: "#59ffffff"
                    visible: episodeCard.progress > 0

                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        radius: 1.5
                        width: parent.width * Math.min(100, episodeCard.progress) / 100
                        color: "#ffffff"
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 4

                Label {
                    Layout.fillWidth: true
                    text: episodeCard.title
                    color: theme.text
                    font.pixelSize: 14
                    font.bold: true
                    elide: Text.ElideRight
                }

                MutedText {
                    Layout.fillWidth: true
                    text: episodeCard.runtime.length > 0 ? episodeCard.subtitle + " · " + episodeCard.runtime : episodeCard.subtitle
                    elide: Text.ElideRight
                }

                MutedText {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    text: episodeCard.overview
                    color: theme.subtle
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
            }
        }
    }

    component IptvChannelCard: Rectangle {
        id: channelCard
        signal activated()
        property string title: ""
        property string groupName: ""
        property string logoUrl: ""
        property int streamCount: 1
        property string resolution: ""

        radius: 10
        color: channelMouse.containsMouse ? theme.elevatedHover : theme.elevated
        border.color: channelMouse.containsMouse ? theme.primary : theme.border
        clip: true
        scale: channelMouse.containsMouse ? 0.985 : 1.0

        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

        MouseArea {
            id: channelMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: channelCard.activated()
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 96
                radius: 8
                color: theme.input
                border.color: theme.border
                clip: true

                Image {
                    id: channelLogoImage
                    anchors.fill: parent
                    anchors.margins: 12
                    source: channelCard.logoUrl
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    visible: channelCard.logoUrl.length > 0
                }

                ThumbnailLoadingIcon {
                    anchors.centerIn: parent
                    iconSize: 24
                    running: channelCard.logoUrl.length > 0 && channelLogoImage.status === Image.Loading
                }

                Label {
                    anchors.centerIn: parent
                    visible: channelCard.logoUrl.length === 0
                    text: channelCard.title.length > 0 ? channelCard.title[0] : "?"
                    color: theme.subtle
                    font.pixelSize: 34
                    font.bold: true
                }
            }

            Label {
                Layout.fillWidth: true
                text: channelCard.title
                color: theme.text
                font.pixelSize: 15
                font.bold: true
                elide: Text.ElideRight
            }

            MutedText {
                Layout.fillWidth: true
                text: channelCard.groupName
                elide: Text.ElideRight
            }

            MutedText {
                Layout.fillWidth: true
                visible: channelCard.streamCount > 1 || channelCard.resolution.length > 0
                text: (channelCard.resolution.length > 0 ? channelCard.resolution + "  " : "")
                    + (channelCard.streamCount > 1
                        ? t("iptv.streamCount").arg(channelCard.streamCount) : "")
                elide: Text.ElideRight
            }
        }
    }

    // Shared row delegate for both transfer list pages. Binds explicitly through
    // the implicit `model` context: redeclaring `required property taskId` here
    // would shadow TransferTaskRow's own properties of the same name and leave
    // every field empty (see VIBEDOCS/WebDAV.md).
    component TransferListDelegate: TransferTaskRow {
        taskId: model.taskId
        title: model.title
        direction: model.direction
        status: model.status
        detail: model.detail
        target: model.target
        bytesDone: model.bytesDone
        bytesTotal: model.bytesTotal
        bytesPerSecond: model.bytesPerSecond
        averageBytesPerSecond: model.averageBytesPerSecond
        bytesRemaining: model.bytesRemaining
        progress: model.progress
        fileCount: model.fileCount
        completedFileCount: model.completedFileCount
        isGroup: model.isGroup
        cancellable: model.cancellable
        canPause: model.canPause
        canResume: model.canResume
        retryable: model.retryable

        onActivated: {
            if (model.isGroup) {
                appViewModel.openTransferGroup(model.taskId)
            }
        }
    }

    component TransferTaskRow: Rectangle {
        id: taskRow
        // Set by the list's remove transition; drives a Behavior-based height
        // collapse (animating `height` directly would fight the implicitHeight
        // binding and snap back when the animation finishes).
        property bool collapsingToZero: false
        property string taskId: ""
        property string title: ""
        property string direction: ""
        property string status: ""
        property string detail: ""
        property string target: ""
        property real bytesDone: 0
        property real bytesTotal: -1
        property real bytesPerSecond: 0
        property real averageBytesPerSecond: 0
        property real bytesRemaining: -1
        property real progress: 0
        property int fileCount: 0
        property int completedFileCount: 0
        property bool isGroup: false
        property bool cancellable: false
        property bool canPause: false
        property bool canResume: false
        property bool retryable: false
        signal activated()

        function directionIcon() {
            if (direction === "upload") {
                return "\u2191"
            }
            if (direction === "mkdir") {
                return "+"
            }
            return "\u2193"
        }

        function statusText() {
            switch (status) {
            case "queued": return t("transfers.statusQueued")
            case "running":
                if (direction === "upload") {
                    return t("transfers.statusUploading")
                }
                if (direction === "mkdir") {
                    return t("transfers.statusCreatingFolder")
                }
                return t("transfers.statusRunning")
            case "retrying": return t("transfers.statusRetrying")
            case "paused": return t("transfers.statusPaused")
            case "done": return t("transfers.statusDone")
            case "failed": return t("transfers.statusFailed")
            case "canceled": return t("transfers.statusCanceled")
            default: return status
            }
        }

        function statusColor() {
            switch (status) {
            case "done": return theme.success
            case "failed": return theme.danger
            case "canceled": return theme.subtle
            case "paused": return theme.warning
            case "running": return theme.primary
            case "retrying": return theme.warning
            default: return theme.warning
            }
        }

        // TransferManager writes machine-readable English detail strings (they also
        // feed the logs); map the known literals and patterns to localized text so
        // the Chinese UI never shows bare "Waiting"/"Retrying in ..." lines. Free
        // form network error text has no mapping and stays as-is.
        function localizedDetail() {
            var text = taskRow.detail
            switch (text) {
            case "Waiting": return t("transfers.detailWaiting")
            case "Running": return t("transfers.detailRunning")
            case "Paused": return t("transfers.detailPaused")
            case "Canceled": return t("transfers.detailCanceled")
            default: break
            }
            var match = text.match(/^Retry attempt (\d+)\/(\d+)$/)
            if (match) {
                return t("transfers.retryAttempt").arg(match[1]).arg(match[2])
            }
            match = text.match(/^Retrying in (\d+) s \(attempt (\d+)\/(\d+)\): ([\s\S]*)$/)
            if (match) {
                return t("transfers.retryingIn")
                    .arg(match[1]).arg(match[2]).arg(match[3]).arg(match[4])
            }
            match = text.match(/^(\d+) \/ (\d+) files$/)
            if (match) {
                return t("transfers.filesProgress").arg(match[1]).arg(match[2])
            }
            return text
        }

        // Upload rows never surface the WebDAV target URL (see VIBEDOCS/WebDAV.md):
        // folder groups report file progress, single files show the estimated
        // finish time derived from the live remaining bytes and rate; other
        // states fall back to the (localized) detail line.
        function uploadStatusText() {
            if (taskRow.status !== "running") {
                return taskRow.localizedDetail()
            }
            if (taskRow.bytesPerSecond > 0 && taskRow.bytesRemaining > 0) {
                var finish = new Date(Date.now()
                    + taskRow.bytesRemaining / taskRow.bytesPerSecond * 1000)
                return t("transfers.finishAt").arg(Qt.formatTime(finish, "hh:mm"))
            }
            if (taskRow.isGroup) {
                return taskRow.completedFileCount + " / " + taskRow.fileCount + " " + t("transfers.files")
            }
            return t("transfers.unknown")
        }

        radius: 8
        color: taskRow.isGroup && groupHover.hovered ? theme.elevatedHover : theme.elevated
        border.color: taskRow.isGroup && groupHover.hovered ? theme.primary : theme.border
        implicitHeight: taskRow.isGroup ? 154 : 116
        height: taskRow.collapsingToZero ? 0 : implicitHeight
        Behavior on height {
            NumberAnimation { duration: 190; easing.type: Easing.InCubic }
        }

        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }

        HoverHandler {
            id: groupHover
            enabled: taskRow.isGroup
            cursorShape: Qt.PointingHandCursor
        }

        TapHandler {
            enabled: taskRow.isGroup
            onTapped: taskRow.activated()
        }

        RowLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 14

            Rectangle {
                Layout.preferredWidth: taskRow.isGroup ? 48 : 42
                Layout.preferredHeight: taskRow.isGroup ? 48 : 42
                Layout.alignment: Qt.AlignTop
                radius: 8
                color: root.withAlpha(taskRow.statusColor(), darkTheme ? 0.18 : 0.11)
                border.color: root.withAlpha(taskRow.statusColor(), 0.42)

                Label {
                    anchors.centerIn: parent
                    text: taskRow.directionIcon()
                    color: taskRow.statusColor()
                    font.pixelSize: 22
                    font.bold: true
                }

                Rectangle {
                    visible: taskRow.isGroup && taskRow.fileCount > 0
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: -5
                    anchors.bottomMargin: -5
                    width: Math.max(20, groupCountLabel.implicitWidth + 8)
                    height: 20
                    radius: 7
                    color: theme.primary

                    Label {
                        id: groupCountLabel
                        anchors.centerIn: parent
                        text: taskRow.fileCount
                        color: "#ffffff"
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: taskRow.title
                        color: theme.text
                        font.pixelSize: 15
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        Layout.preferredWidth: statusLabel.implicitWidth + 16
                        Layout.preferredHeight: 24
                        radius: 7
                        color: root.withAlpha(taskRow.statusColor(), darkTheme ? 0.16 : 0.10)

                        Label {
                            id: statusLabel
                            anchors.centerIn: parent
                            text: taskRow.statusText()
                            color: taskRow.statusColor()
                            font.pixelSize: 12
                            font.bold: true
                        }
                    }
                }

                MutedText {
                    Layout.fillWidth: true
                    text: taskRow.status === "failed" || taskRow.status === "retrying"
                        ? taskRow.localizedDetail()
                        : taskRow.direction === "upload" ? taskRow.uploadStatusText()
                            : taskRow.direction === "mkdir" ? taskRow.localizedDetail() : taskRow.target
                    color: taskRow.status === "failed"
                        ? theme.danger
                        : taskRow.status === "retrying" ? theme.warning : theme.muted
                    elide: Text.ElideMiddle
                }

                // Custom transfer progress bar (see VIBEDOCS/WebDAV.md):
                // rounded capsule track with a status-tinted gradient fill that ramps
                // smoothly between updates, plus a right-aligned percentage readout.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: taskRow.direction !== "mkdir"

                    Rectangle {
                        id: transferProgressTrack
                        Layout.fillWidth: true
                        Layout.preferredHeight: 7
                        Layout.alignment: Qt.AlignVCenter
                        radius: height / 2
                        color: theme.input
                        border.color: theme.border
                        border.width: 1

                        Rectangle {
                            id: transferProgressFill
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 1
                            // One inset pixel each side keeps the fill inside the track
                            // border; a tiny nub while running shows a stalled-but-alive
                            // transfer instead of an empty track.
                            width: Math.max(taskRow.status === "running" ? 5 : 0,
                                            (transferProgressTrack.width - 2) * Math.max(0, Math.min(1, taskRow.progress)))
                            height: transferProgressTrack.height - 2
                            radius: height / 2
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: root.withAlpha(taskRow.statusColor(), 0.45) }
                                GradientStop { position: 1.0; color: taskRow.statusColor() }
                            }

                            Behavior on width { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
                        }
                    }

                    Label {
                        Layout.preferredWidth: 40
                        Layout.alignment: Qt.AlignVCenter
                        text: Math.round(Math.max(0, Math.min(1, taskRow.progress)) * 100) + "%"
                        color: taskRow.statusColor()
                        font.pixelSize: 11
                        font.bold: true
                        horizontalAlignment: Text.AlignRight
                    }
                }

                RowLayout {
                    Layout.fillWidth: true

                    MutedText {
                        Layout.fillWidth: true
                        text: taskRow.isGroup
                            ? taskRow.completedFileCount + " / " + taskRow.fileCount + " " + t("transfers.files")
                            : taskRow.bytesTotal > 0
                                ? root.formatBytes(taskRow.bytesDone) + " / " + root.formatBytes(taskRow.bytesTotal)
                                : taskRow.localizedDetail()
                        elide: Text.ElideRight
                    }

                    MutedText {
                        visible: taskRow.isGroup
                        text: taskRow.bytesTotal >= 0
                            ? root.formatBytes(taskRow.bytesDone) + " / " + root.formatBytes(taskRow.bytesTotal)
                            : t("transfers.unknown")
                        elide: Text.ElideRight
                    }

                    MutedText {
                        visible: !taskRow.isGroup
                            && taskRow.status === "running"
                            && taskRow.bytesPerSecond > 0
                        text: (taskRow.direction === "upload" ? "\u2191 " : "\u2193 ")
                            + root.formatBytes(taskRow.bytesPerSecond) + "/s"
                        color: theme.text
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: taskRow.isGroup
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: t("transfers.speed") + "  "
                            + root.formatBytes(taskRow.bytesPerSecond) + "/s"
                        color: taskRow.bytesPerSecond > 0 ? theme.primary : theme.muted
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 14
                        color: theme.border
                    }

                    Label {
                        Layout.fillWidth: true
                        text: t("transfers.averageSpeed") + "  "
                            + root.formatBytes(taskRow.averageBytesPerSecond) + "/s"
                        color: taskRow.averageBytesPerSecond > 0 ? theme.success : theme.muted
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 14
                        color: theme.border
                    }

                    Label {
                        Layout.fillWidth: true
                        text: (taskRow.direction === "upload"
                                ? t("transfers.remainingUpload") : t("transfers.remainingDownload")) + "  "
                            + (taskRow.bytesRemaining >= 0
                                ? root.formatBytes(taskRow.bytesRemaining)
                                : t("transfers.unknown"))
                        color: taskRow.bytesRemaining > 0 ? theme.warning : theme.muted
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                    }
                }
            }

            ColumnLayout {
                Layout.fillHeight: true
                spacing: 4

                RowLayout {
                    Layout.alignment: Qt.AlignTop | Qt.AlignRight
                    spacing: 4

                    IconButton {
                        visible: taskRow.retryable
                        text: "\u21bb"
                        onClicked: appViewModel.retryTransfer(taskRow.taskId)
                        ToolTip.visible: hovered
                        ToolTip.text: taskRow.isGroup
                            ? t("transfers.retryTask")
                            : taskRow.direction === "upload"
                                ? t("transfers.retryUpload")
                                : t("transfers.retryFile")
                    }

                    IconButton {
                        visible: taskRow.canPause || taskRow.canResume
                        text: taskRow.canResume ? "\u25b6" : "\u2016"
                        onClicked: {
                            if (taskRow.canResume) {
                                appViewModel.resumeTransfer(taskRow.taskId)
                            } else {
                                appViewModel.pauseTransfer(taskRow.taskId)
                            }
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: taskRow.direction === "upload"
                            ? taskRow.canResume
                                ? t("transfers.resumeUpload")
                                : t("transfers.pauseUpload")
                            : taskRow.canResume
                                ? t("transfers.resume")
                                : t("transfers.pause")
                    }

                    IconButton {
                        visible: taskRow.cancellable
                            && taskRow.status !== "done"
                            && taskRow.status !== "canceled"
                        text: "\u00d7"
                        danger: taskRow.isGroup
                        onClicked: appViewModel.cancelTransfer(taskRow.taskId)
                        ToolTip.visible: hovered
                        ToolTip.text: taskRow.isGroup
                            ? t("transfers.cancelTask")
                            : taskRow.direction === "upload"
                                ? t("transfers.cancelUpload")
                                : t("transfers.cancelFile")
                    }
                }

                Item { Layout.fillHeight: true }

                Label {
                    visible: taskRow.isGroup
                    Layout.alignment: Qt.AlignHCenter | Qt.AlignBottom
                    text: "\u203a"
                    color: groupHover.hovered ? theme.primary : theme.muted
                    font.pixelSize: 28
                    font.bold: true
                    ToolTip.visible: groupHover.hovered
                    ToolTip.text: t("transfers.openDetails")
                }
            }
        }
    }

    component TransferSummaryBlock: ColumnLayout {
        property string label: ""
        property string value: ""
        property color valueColor: theme.text

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        Layout.horizontalStretchFactor: 2
        spacing: 4

        MutedText {
            Layout.fillWidth: true
            text: label
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }

        Label {
            Layout.fillWidth: true
            text: value
            color: valueColor
            font.pixelSize: 20
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }

    // One slide-in/out half of the remaining-bytes tile (see below).
    component TransferRemainingVariant: ColumnLayout {
        id: remainingVariant
        property string label: ""
        property string value: ""
        property color valueColor: theme.text
        property bool shown: true
        // Where the variant parks while hidden: the download half exits to the
        // left, the upload half exits to the right, so the swap reads as one
        // continuous carousel pass instead of two independent fades.
        property real hiddenOffset: 16

        width: parent ? parent.width : 0
        x: shown ? 0 : hiddenOffset
        opacity: shown ? 1 : 0
        visible: opacity > 0.001
        spacing: 4

        Behavior on x { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        MutedText {
            Layout.fillWidth: true
            text: label
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }

        Label {
            Layout.fillWidth: true
            text: remainingVariant.value
            color: remainingVariant.valueColor
            font.pixelSize: 20
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }

    // Remaining-bytes summary tile: detects the live direction mix from the
    // unfinished top-level tasks (see VIBEDOCS/WebDAV.md). Downloads-only or
    // uploads-only shows that reading; when both run, the readings cross-slide
    // every 4 s and a click flips them immediately (restarting the rotation).
    component TransferRemainingSummaryBlock: Item {
        id: remainingTile
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        Layout.horizontalStretchFactor: 2
        // Matches the other summary blocks' implicit content height so RowLayout
        // vertical centering stays aligned across the row.
        implicitHeight: 48
        clip: true

        readonly property bool hasDownloads: appViewModel.transferHasActiveDownloads
        readonly property bool hasUploads: appViewModel.transferHasActiveUploads
        readonly property bool rotating: hasDownloads && hasUploads
        property bool flipState: false
        readonly property bool showUpload: rotating
            ? flipState
            : (hasUploads && !hasDownloads)

        onRotatingChanged: remainingTile.flipState = false

        Timer {
            id: remainingRotateTimer
            interval: 4000
            repeat: true
            running: remainingTile.rotating
            onTriggered: remainingTile.flipState = !remainingTile.flipState
        }

        TransferRemainingVariant {
            label: t("transfers.remainingDownload")
            value: appViewModel.transferRemainingBytes >= 0
                ? root.formatBytes(appViewModel.transferRemainingBytes)
                : t("transfers.unknown")
            valueColor: appViewModel.transferRemainingBytes > 0 ? theme.warning : theme.text
            shown: !remainingTile.showUpload
            hiddenOffset: -16
            height: remainingTile.height
        }

        TransferRemainingVariant {
            label: t("transfers.remainingUpload")
            value: appViewModel.transferRemainingUploadBytes >= 0
                ? root.formatBytes(appViewModel.transferRemainingUploadBytes)
                : t("transfers.unknown")
            valueColor: appViewModel.transferRemainingUploadBytes > 0 ? theme.warning : theme.text
            shown: remainingTile.showUpload
            hiddenOffset: 16
            height: remainingTile.height
        }

        MouseArea {
            anchors.fill: parent
            enabled: remainingTile.rotating
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                remainingTile.flipState = !remainingTile.showUpload
                remainingRotateTimer.restart()
            }
            ToolTip.visible: containsMouse && remainingTile.rotating
            ToolTip.text: t("transfers.remainingSwitchHint")
        }
    }

    component TransferRateSummaryBlock: ColumnLayout {
        property string label: ""
        property real downloadRate: 0
        property real uploadRate: 0

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        Layout.horizontalStretchFactor: 3
        Layout.alignment: Qt.AlignVCenter
        spacing: 2
        clip: true

        MutedText {
            Layout.fillWidth: true
            text: label
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 5

            Label {
                text: "\u2193 " + t("transfers.downloadRate")
                color: theme.muted
                font.pixelSize: 11
            }
            Label {
                text: root.formatBytes(downloadRate) + "/s"
                color: downloadRate > 0 ? theme.primary : theme.text
                font.pixelSize: 12
                font.bold: true
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 5

            Label {
                text: "\u2191 " + t("transfers.uploadRate")
                color: theme.muted
                font.pixelSize: 11
            }
            Label {
                text: root.formatBytes(uploadRate) + "/s"
                color: uploadRate > 0 ? theme.success : theme.text
                font.pixelSize: 12
                font.bold: true
            }
        }
    }

    component DetailEpisodeCard: Item {
        id: detailEpisodeCard
        signal activated()
        property string title: ""
        property string episodeLabel: ""
        property string overview: ""
        property string imageUrl: ""
        property real progress: 0
        property bool played: false
        property bool selected: false

        implicitWidth: 330
        implicitHeight: 228
        scale: episodeMouse.pressed ? 0.985 : episodeMouse.containsMouse ? 1.018 : 1.0
        Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

        MouseArea {
            id: episodeMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: detailEpisodeCard.activated()
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 8

            PosterImage {
                Layout.fillWidth: true
                Layout.preferredHeight: 154
                radius: 12
                hasOverlayBorder: true
                highlighted: episodeMouse.containsMouse && !detailEpisodeCard.selected
                imageUrl: detailEpisodeCard.imageUrl
                fallbackText: detailEpisodeCard.title.length > 0 ? detailEpisodeCard.title[0] : "?"

                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: episodeMouse.containsMouse ? "#12000000" : "transparent"
                }

                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: "transparent"
                    border.color: detailEpisodeCard.selected ? theme.mediaFocus
                        : episodeMouse.containsMouse ? "transparent" : theme.border
                    border.width: detailEpisodeCard.selected ? 2 : 1
                    z: 3
                }

                Rectangle {
                    visible: detailEpisodeCard.played
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: 10
                    width: 27
                    height: 27
                    radius: width / 2
                    color: theme.mediaAccent
                    z: 4

                    Label {
                        anchors.centerIn: parent
                        text: "\u2713"
                        color: theme.mediaInk
                        font.pixelSize: 17
                        font.bold: true
                    }
                }

                WatchProgress {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 12
                    percentage: detailEpisodeCard.progress
                    z: 4
                }
            }

            Label {
                Layout.fillWidth: true
                text: detailEpisodeCard.episodeLabel.length > 0
                    ? detailEpisodeCard.episodeLabel + " · " + detailEpisodeCard.title
                    : detailEpisodeCard.title
                color: theme.text
                font.pixelSize: 15
                font.bold: true
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: detailEpisodeCard.overview
                color: theme.muted
                font.pixelSize: 13
                lineHeight: 1.12
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                verticalAlignment: Text.AlignTop
            }
        }
    }

    component DetailAction: Button {
        id: detailAction
        property bool highlightedState: false
        property string hint: ""
        hoverEnabled: true
        implicitHeight: 46
        implicitWidth: Math.max(46, implicitContentWidth + 28)
        font.pixelSize: 19
        Accessible.name: hint || text
        ToolTip.visible: hint.length > 0 && (hovered || visualFocus)
        ToolTip.text: hint
        opacity: enabled ? 1 : 0.55
        contentItem: Label {
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: detailAction.text
            color: detailAction.highlightedState ? theme.mediaFocus : theme.text
            font: detailAction.font
        }
        background: Rectangle {
            radius: height / 2
            color: root.withAlpha(detailAction.highlightedState ? theme.mediaFocus : theme.text,
                detailAction.down ? 0.24 : detailAction.hovered ? 0.17 : 0.09)
            border.color: detailAction.visualFocus ? theme.mediaFocus : root.withAlpha(theme.text, 0.13)
            Behavior on color { ColorAnimation { duration: 120 } }
        }
    }

    component StreamInfoCard: Rectangle {
        id: streamCard
        required property var modelData
        readonly property color tint: theme.mediaFocus
        radius: theme.panelRadius
        color: root.withAlpha(theme.surface, 0.88)
        border.color: root.withAlpha(theme.text, 0.10)

        RowLayout {
            id: streamHeading
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 20 }
            height: 26
            spacing: 10

            Canvas {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                property color ink: streamCard.tint
                property bool video: streamCard.modelData.video
                onInkChanged: requestPaint()
                onVideoChanged: requestPaint()
                onPaint: {
                    const pen = getContext("2d")
                    pen.clearRect(0, 0, 24, 24)
                    pen.strokeStyle = ink
                    pen.lineWidth = 1.8
                    pen.lineCap = "round"
                    pen.lineJoin = "round"
                    pen.beginPath()
                    if (video) {
                        pen.roundedRect(1.5, 5.5, 14, 13, 3, 3)
                        pen.moveTo(15.5, 10)
                        pen.lineTo(22, 6)
                        pen.lineTo(22, 18)
                        pen.lineTo(15.5, 14)
                    } else {
                        pen.moveTo(2, 9)
                        pen.lineTo(6, 9)
                        pen.lineTo(11, 5)
                        pen.lineTo(11, 19)
                        pen.lineTo(6, 15)
                        pen.lineTo(2, 15)
                        pen.closePath()
                        pen.moveTo(15, 9)
                        pen.quadraticCurveTo(18, 12, 15, 15)
                        pen.moveTo(18.5, 5.5)
                        pen.quadraticCurveTo(25, 12, 18.5, 18.5)
                    }
                    pen.stroke()
                }
            }
            Label {
                Layout.fillWidth: true
                text: streamCard.modelData.video ? t("webdav.video") : t("webdav.audio")
                color: theme.text
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            Rectangle {
                visible: streamCard.modelData.isDefault
                implicitWidth: defaultLabel.implicitWidth + 20
                implicitHeight: 24
                radius: height / 2
                color: theme.selectionTint
                Label {
                    id: defaultLabel
                    anchors.centerIn: parent
                    text: "✓  " + t("webdav.modeDefault")
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: streamCard.tint
                }
            }
        }
        Rectangle {
            anchors { left: streamHeading.left; right: streamHeading.right; top: streamHeading.bottom; topMargin: 14 }
            height: 1
            color: streamCard.border.color
        }
        Column {
            anchors { left: streamHeading.left; right: streamHeading.right; top: streamHeading.bottom; topMargin: 25 }
            Repeater {
                model: streamCard.modelData.rows
                delegate: RowLayout {
                    required property var modelData
                    width: parent.width
                    height: 29
                    spacing: 14
                    Label {
                        Layout.preferredWidth: 114
                        text: t(modelData.label)
                        color: theme.muted
                        font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: modelData.value ?? t(modelData.flag ? "stream.yes" : "stream.no")
                        textFormat: Text.PlainText
                        color: theme.text
                        font.pixelSize: 14
                        elide: Text.ElideRight
                        HoverHandler { id: streamHover }
                        ToolTip.visible: truncated && streamHover.hovered
                        ToolTip.delay: 350
                        ToolTip.text: "<span>" + text.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</span>"
                    }
                }
            }
        }
    }

    component DetailPage: Item {
        id: detailPage
        clip: true

        readonly property var backgroundImageUrls: appViewModel.selectedItemBackdropUrls
        readonly property string backgroundImageUrl: backgroundImageUrls.length > 0
                && backdropRotationIndex >= 0
                && backdropRotationIndex < backgroundImageUrls.length
            ? backgroundImageUrls[backdropRotationIndex]
            : ""
        readonly property var info: appViewModel.detailInfo
        property bool expanded: false
        readonly property real heroHeight: Math.max(445, Math.min(730, height * 0.68))
        readonly property color pageBackground: Qt.tint(theme.bg,
            root.withAlpha(detailPalette.centerTint, darkTheme ? 0.40 : 0.46))
        PosterPalette {
            id: detailPalette
            artwork: detailPage.activeBackdropLayer === 0 ? detailBackdropA : detailBackdropB
        }
        readonly property color heroPrimaryText: theme.text
        readonly property color heroSecondaryText: darkTheme ? "#DDDDE1" : "#36363D"
        property string activeBackdropUrl: ""
        property string pendingBackdropUrl: ""
        property int activeBackdropLayer: 0
        property int pendingBackdropLayer: -1
        property int backdropRotationIndex: 0
        property string lastAnimatedItemId: ""

        function backdropIndexForUrl(url) {
            for (var index = 0; index < backgroundImageUrls.length; ++index) {
                if (backgroundImageUrls[index] === url) {
                    return index
                }
            }
            return -1
        }

        function synchronizeBackdrops() {
            if (backgroundImageUrls.length === 0) {
                backdropRotationIndex = 0
                requestBackdrop("")
                return
            }

            var activeIndex = backdropIndexForUrl(activeBackdropUrl)
            if (activeIndex >= 0) {
                backdropRotationIndex = activeIndex
                return
            }

            backdropRotationIndex = 0
            if (!appViewModel.episodeSwitching || activeBackdropUrl.length === 0) {
                requestBackdrop(backgroundImageUrl)
            }
        }

        function advanceBackdrop() {
            if (backgroundImageUrls.length < 2 || pendingBackdropLayer >= 0) {
                return
            }
            backdropRotationIndex = (backdropRotationIndex + 1) % backgroundImageUrls.length
            requestBackdrop(backgroundImageUrl)
        }

        function requestBackdrop(url) {
            var normalizedUrl = url || ""
            if (normalizedUrl.length === 0) {
                if (appViewModel.episodeSwitching && activeBackdropUrl.length > 0) {
                    return
                }
                pendingBackdropLayer = -1
                pendingBackdropUrl = ""
                activeBackdropUrl = ""
                detailBackdropA.source = ""
                detailBackdropB.source = ""
                return
            }
            if (normalizedUrl === activeBackdropUrl || normalizedUrl === pendingBackdropUrl) {
                return
            }

            pendingBackdropUrl = normalizedUrl
            pendingBackdropLayer = activeBackdropLayer === 0 ? 1 : 0
            if (pendingBackdropLayer === 0) {
                detailBackdropA.source = normalizedUrl
            } else {
                detailBackdropB.source = normalizedUrl
            }
        }

        function commitBackdrop(layer) {
            if (pendingBackdropLayer !== layer) {
                return
            }
            activeBackdropLayer = layer
            activeBackdropUrl = pendingBackdropUrl
            pendingBackdropUrl = ""
            pendingBackdropLayer = -1
        }

        function rejectBackdrop(layer) {
            if (pendingBackdropLayer !== layer) {
                return
            }
            pendingBackdropUrl = ""
            pendingBackdropLayer = -1
        }

        function animateSelectedItem() {
            if (appViewModel.selectedItemId.length === 0
                    || appViewModel.selectedItemId === lastAnimatedItemId) {
                return
            }
            lastAnimatedItemId = appViewModel.selectedItemId
            expanded = false
            detailFlick.contentY = 0
            if (appViewModel.pageTransitionsEnabled) detailContentFade.restart()
        }

        onBackgroundImageUrlsChanged: {
            Qt.callLater(synchronizeBackdrops)
        }

        Component.onCompleted: {
            synchronizeBackdrops()
            animateSelectedItem()
        }

        Connections {
            target: appViewModel

            function onEpisodeSwitchingChanged() {
                if (!appViewModel.episodeSwitching) {
                    detailPage.synchronizeBackdrops()
                }
            }

            function onSelectedItemChanged() {
                detailPage.animateSelectedItem()
                Qt.callLater(function() {
                    episodeRail.revealSelectedEpisode(true)
                })
            }
        }

        NumberAnimation {
            id: detailContentFade
            target: detailHeroContent
            property: "opacity"
            from: 0.82
            to: 1.0
            duration: 180
            easing.type: Easing.OutCubic
        }

        Timer {
            interval: 12000
            repeat: true
            running: appViewModel.currentView === "details"
                && detailPage.backgroundImageUrls.length > 1
                && !appViewModel.episodeSwitching
            onTriggered: detailPage.advanceBackdrop()
        }

        Rectangle {
            anchors.fill: parent
            color: theme.bg
        }

        Popup {
            id: detailSearchPopup
            // Same expand-from-button transition as the home search popup:
            // the panel grows out of the search pill and collapses back into it.
            x: {
                if (!detailSearchButton) {
                    return Math.max(22, detailPage.width - width - 28)
                }
                var buttonPosition = detailSearchButton.mapToItem(detailPage, 0, 0)
                return Math.max(16, buttonPosition.x + detailSearchButton.width - width)
            }
            y: {
                if (!detailSearchButton) {
                    return 26
                }
                var buttonPosition = detailSearchButton.mapToItem(detailPage, 0, 0)
                return buttonPosition.y + (detailSearchButton.height - height) / 2
            }
            readonly property real expandedWidth: Math.min(460,
                Math.max(240, detailPage.width - 48))
            readonly property real expandedHeight: 66
            width: expandedWidth
            height: expandedHeight
            padding: 12
            clip: true
            modal: false
            focus: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            z: 30

            enter: Transition {
                ParallelAnimation {
                    NumberAnimation {
                        property: "opacity"
                        from: 0
                        to: 1
                        duration: 220
                        easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        property: "width"
                        from: detailSearchButton ? detailSearchButton.width : 46
                        to: detailSearchPopup.expandedWidth
                        duration: 220
                        easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        property: "height"
                        from: detailSearchButton ? detailSearchButton.height : 46
                        to: detailSearchPopup.expandedHeight
                        duration: 220
                        easing.type: Easing.OutCubic
                    }
                }
            }

            exit: Transition {
                ParallelAnimation {
                    NumberAnimation {
                        property: "opacity"
                        from: 1
                        to: 0
                        duration: 170
                        easing.type: Easing.InCubic
                    }
                    NumberAnimation {
                        property: "width"
                        from: detailSearchPopup.expandedWidth
                        to: detailSearchButton ? detailSearchButton.width : 46
                        duration: 150
                        easing.type: Easing.InCubic
                    }
                    NumberAnimation {
                        property: "height"
                        from: detailSearchPopup.expandedHeight
                        to: detailSearchButton ? detailSearchButton.height : 46
                        duration: 150
                        easing.type: Easing.InCubic
                    }
                }
            }

            background: Rectangle {
                radius: 14
                color: root.withAlpha(theme.surface, darkTheme ? 0.97 : 0.99)
                border.color: root.withAlpha(theme.primary, 0.52)
                border.width: 1
            }

            contentItem: MediaServerSearchBar {}

            onOpened: Qt.callLater(function() {
                if (detailSearchPopup.contentItem) {
                    detailSearchPopup.contentItem.focusInput()
                }
            })
        }

        Flickable {
            id: detailFlick
            anchors.fill: parent
            contentWidth: width
            contentHeight: detailColumn.implicitHeight + 28
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
            }

            Rectangle {
                y: detailHero.height - 1
                width: detailFlick.width
                height: Math.max(320, detailFlick.height * 0.64)
                gradient: Gradient {
                    GradientStop { position: 0; color: detailPage.pageBackground }
                    GradientStop { position: 1; color: theme.bg }
                }
            }

            ColumnLayout {
                id: detailColumn
                width: detailFlick.width
                spacing: 0

                Item {
                    id: detailHero
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(detailPage.heroHeight, detailHeroContent.implicitHeight + 112)
                    clip: true

                    Image {
                        sourceSize.width: 1920
                        id: detailBackdropA
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        cache: true
                        opacity: detailPage.activeBackdropLayer === 0 ? 1 : 0

                        Behavior on opacity {
                            NumberAnimation { duration: detailPalette.duration; easing.type: Easing.InOutCubic }
                        }

                        onStatusChanged: {
                            if (status === Image.Ready) {
                                detailPage.commitBackdrop(0)
                            } else if (status === Image.Error) {
                                detailPage.rejectBackdrop(0)
                            }
                        }
                    }

                    Image {
                        sourceSize.width: 1920
                        id: detailBackdropB
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        cache: true
                        opacity: detailPage.activeBackdropLayer === 1 ? 1 : 0

                        Behavior on opacity {
                            NumberAnimation { duration: detailPalette.duration; easing.type: Easing.InOutCubic }
                        }

                        onStatusChanged: {
                            if (status === Image.Ready) {
                                detailPage.commitBackdrop(1)
                            } else if (status === Image.Error) {
                                detailPage.rejectBackdrop(1)
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: parent.width
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop {
                                position: 0.0
                                color: root.withAlpha(detailPage.pageBackground, darkTheme ? 0.94 : 0.96)
                            }
                            GradientStop {
                                position: 0.48
                                color: root.withAlpha(detailPage.pageBackground, darkTheme ? 0.78 : 0.86)
                            }
                            GradientStop { position: 1.0; color: root.withAlpha(detailPage.pageBackground, 0.0) }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: Math.min(parent.height * 0.68, 500)
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: root.withAlpha(detailPage.pageBackground, 0.0) }
                            GradientStop {
                                position: 0.34
                                color: root.withAlpha(detailPage.pageBackground, darkTheme ? 0.38 : 0.48)
                            }
                            GradientStop {
                                position: 0.72
                                color: root.withAlpha(detailPage.pageBackground, darkTheme ? 0.74 : 0.83)
                            }
                            GradientStop { position: 1.0; color: detailPage.pageBackground }
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        visible: detailPage.activeBackdropUrl.length === 0
                            && detailPage.pendingBackdropUrl.length === 0
                        gradient: Gradient {
                            GradientStop { position: 0; color: theme.elevated }
                            GradientStop { position: 1; color: theme.bg }
                        }
                    }

                    ThumbnailLoadingIcon {
                        anchors.centerIn: parent
                        running: detailPage.pendingBackdropLayer >= 0
                            && detailPage.activeBackdropUrl.length === 0
                        iconSize: 42
                    }

                    ColumnLayout {
                        id: detailHeroContent
                        anchors.left: parent.left
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: theme.mediaGutter
                        anchors.bottomMargin: 28
                        width: Math.min(690, detailPage.width * 0.58)
                        spacing: detailPage.height < 790 ? 8 : 11

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: appViewModel.selectedItemLogoUrl.length > 0
                                    && detailTitleLogo.status !== Image.Error
                                ? Math.round(detailPage.heroHeight * 0.16)
                                : detailTitleText.implicitHeight

                            Image {
                                id: detailTitleLogo
                                anchors.left: parent.left
                                anchors.top: parent.top
                                width: Math.min(parent.width, 450)
                                height: parent.height
                                source: appViewModel.selectedItemLogoUrl
                                sourceSize.width: 900
                                fillMode: Image.PreserveAspectFit
                                horizontalAlignment: Image.AlignLeft
                                verticalAlignment: Image.AlignVCenter
                                asynchronous: true
                                cache: true
                                visible: status === Image.Ready
                                opacity: status === Image.Ready ? 1 : 0

                                Behavior on opacity {
                                    NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                                }
                            }

                            Label {
                                id: detailTitleText
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                text: appViewModel.selectedItemSeriesName || appViewModel.selectedItemName
                                color: detailPage.heroPrimaryText
                                font.pixelSize: Math.max(36, Math.min(54, detailPage.width * 0.041))
                                font.weight: Font.DemiBold
                                wrapMode: Text.WordWrap
                                maximumLineCount: detailPage.heroHeight < 500 ? 1 : 2
                                elide: Text.ElideRight
                                style: Text.Raised
                                styleColor: darkTheme ? "#55000000" : "#99ffffff"
                                visible: detailTitleLogo.status !== Image.Ready
                                opacity: visible ? 1 : 0

                                Behavior on opacity {
                                    NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            readonly property bool showEpisodeTitle: appViewModel.selectedItemType === "Episode"
                                && (detailTitleLogo.status === Image.Ready || appViewModel.selectedItemSeriesName.length > 0)
                                && appViewModel.selectedItemName !== appViewModel.selectedItemSeriesName
                            text: [appViewModel.selectedItemSeasonEpisode,
                                showEpisodeTitle ? appViewModel.selectedItemName : ""].filter(Boolean).join(" · ")
                            color: theme.mediaFocus
                            font.pixelSize: 15
                            font.bold: true
                            elide: Text.ElideRight
                        }

                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: detailPage.info.original || ""
                            visible: text.length > 0
                            color: detailPage.heroSecondaryText
                            font.pixelSize: 16
                            elide: Text.ElideRight
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            visible: !!detailPage.info.rating || appViewModel.selectedItemMeta.length > 0
                            Label {
                                id: ratingLabel
                                visible: !!detailPage.info.rating
                                text: "★ " + (detailPage.info.rating || "")
                                color: darkTheme ? "#FFD179" : "#874700"
                                font.pixelSize: 19
                                font.bold: true
                                Accessible.name: t("details.rating") + " " + text
                                ToolTip.visible: ratingHover.hovered
                                ToolTip.text: t("details.rating")
                                HoverHandler { id: ratingHover }
                            }
                            Label {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: appViewModel.selectedItemMeta
                                color: detailPage.heroPrimaryText
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            Layout.preferredHeight: implicitHeight
                            spacing: 7
                            visible: badgeList.count > 0
                            Repeater {
                                id: badgeList
                                model: detailPage.info.badges || []
                                delegate: Rectangle {
                                    required property string modelData
                                    width: badgeLabel.implicitWidth + 16
                                    height: 24
                                    radius: 6
                                    color: root.withAlpha(theme.text, 0.065)
                                    border.color: root.withAlpha(theme.text, 0.24)
                                    Label {
                                        id: badgeLabel
                                        anchors.centerIn: parent
                                        textFormat: Text.PlainText
                                        text: parent.modelData
                                        color: theme.text
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }

                        Label {
                            id: synopsis
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: appViewModel.selectedItemOverview || t("details.noOverview")
                            color: detailPage.heroSecondaryText
                            font.pixelSize: 16
                            lineHeight: 1.16
                            wrapMode: Text.Wrap
                            maximumLineCount: detailPage.expanded ? 2147483647 : 3
                            elide: detailPage.expanded ? Text.ElideNone : Text.ElideRight
                        }

                        Button {
                            id: expandSynopsis
                            visible: synopsis.truncated || detailPage.expanded
                            padding: 0
                            background: null
                            text: t(detailPage.expanded ? "details.collapse" : "details.expand")
                            contentItem: Label {
                                text: expandSynopsis.text
                                color: theme.mediaFocus
                                font.pixelSize: 14
                                font.bold: true
                                font.underline: expandSynopsis.hovered || expandSynopsis.visualFocus
                            }
                            onClicked: {
                                detailPage.expanded = !detailPage.expanded
                                if (!detailPage.expanded) detailFlick.contentY = 0
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            visible: text.length > 0
                            text: [detailPage.info.directors ? t("details.director") + "  " + detailPage.info.directors : "",
                                   detailPage.info.cast ? t("details.cast") + "  " + detailPage.info.cast : ""].filter(Boolean).join("     ")
                            font.pixelSize: 14
                            color: detailPage.heroSecondaryText
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 540
                            Layout.topMargin: 4
                            spacing: 10
                            visible: detailPage.info.total > 0 || detailPage.info.position > 0
                            Label {
                                visible: detailPage.info.total > 0
                                text: t(detailPage.info.fullCount ? "details.seriesCount" : "details.seasonCount")
                                    .arg(detailPage.info.watched || 0).arg(detailPage.info.total || 0)
                                color: theme.text
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                            Label {
                                visible: detailPage.info.position > 0
                                text: root.formatPlaybackTime(detailPage.info.position)
                                color: theme.text
                                font.pixelSize: 14
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 4
                                radius: 2
                                color: root.withAlpha(theme.text, 0.16)
                                visible: detailPage.info.total > 0 || detailPage.info.duration > 0
                                Rectangle {
                                    height: parent.height
                                    radius: 2
                                    width: parent.width * (detailPage.info.position > 0 && detailPage.info.duration > 0
                                        ? detailPage.info.position / detailPage.info.duration
                                        : (detailPage.info.watched || 0) / Math.max(1, detailPage.info.total || 0))
                                    color: theme.mediaFocus
                                }
                            }
                            Label {
                                visible: detailPage.info.position > 0 && detailPage.info.duration > 0
                                text: t("details.left").arg(root.formatPlaybackTime(detailPage.info.duration - detailPage.info.position))
                                color: detailPage.heroSecondaryText
                                font.pixelSize: 14
                            }
                        }

                        RowLayout {
                            spacing: 10
                            Layout.topMargin: 5
                            enabled: !appViewModel.loading && !detailPage.info.pending
                            MediaActionButton {
                                id: detailPlayButton
                                enabled: !!detailPage.info.playable
                                Layout.minimumWidth: 156
                                Layout.preferredHeight: 48
                                text: "▶   " + t(detailPage.info.resume ? "action.continue" : "action.play")
                                    + (detailPage.info.episode ? "   " + detailPage.info.episode : "")
                                onClicked: appViewModel.playSelectedItem()
                            }
                            DetailAction {
                                visible: detailPage.info.position > 0
                                text: "↻  " + t("details.restart")
                                font.pixelSize: 14
                                font.bold: true
                                onClicked: appViewModel.restartSelectedItem()
                            }
                            DetailAction {
                                highlightedState: !!detailPage.info.favorite
                                text: highlightedState ? "♥" : "♡"
                                hint: t(highlightedState ? "details.unfavorite" : "details.favorite")
                                onClicked: appViewModel.toggleFavorite()
                            }
                            DetailAction {
                                highlightedState: !!detailPage.info.played
                                text: highlightedState ? "✓" : "○"
                                hint: appViewModel.selectedItemIsSeries
                                    ? t(highlightedState ? "details.unwatchedSeries" : "details.watchedSeries")
                                    : t(highlightedState ? "details.unwatched" : "details.watched")
                                onClicked: appViewModel.togglePlayed()
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: theme.mediaGutter
                    Layout.rightMargin: theme.mediaGutter
                    Layout.topMargin: 8
                    visible: appViewModel.selectedItemHasSeriesEpisodes
                    spacing: 12

                    Label {
                        Layout.fillWidth: true
                        visible: appViewModel.seriesSeasons.count <= 1
                        text: appViewModel.selectedSeasonName || t("details.seasonsEpisodes")
                        color: theme.text
                        font.pixelSize: 22
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: appViewModel.seriesSeasons.count > 1 ? 44 : 0
                        visible: appViewModel.seriesSeasons.count > 1
                        orientation: ListView.Horizontal
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 10
                        model: appViewModel.seriesSeasons
                        clip: true
                        cacheBuffer: 190
                        reuseItems: true

                        delegate: SeasonPill {
                            width: Math.min(190, Math.max(104, model.name.length * 9 + 34))
                            height: 38
                            title: model.name
                            selected: model.itemId === appViewModel.selectedSeasonId
                            onActivated: appViewModel.selectSeason(index)
                        }
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: appViewModel.seriesEpisodes.count > 0 ? 46 : 0
                        visible: appViewModel.seriesEpisodes.count > 0
                        orientation: ListView.Horizontal
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 10
                        model: appViewModel.seriesEpisodes
                        clip: true
                        cacheBuffer: 190
                        reuseItems: true

                        delegate: Rectangle {
                            readonly property bool currentEpisode: model.itemId === detailPage.info.targetId
                            width: 38
                            height: 38
                            radius: width / 2
                            color: currentEpisode ? theme.mediaAccent
                                : episodeNumberMouse.containsMouse ? theme.elevatedHover
                                : theme.elevated
                            border.color: currentEpisode ? theme.mediaAccent : theme.border

                            Behavior on color {
                                ColorAnimation { duration: 140; easing.type: Easing.OutCubic }
                            }

                            Label {
                                anchors.centerIn: parent
                                text: model.indexNumber > 0 ? model.indexNumber : index + 1
                                color: parent.currentEpisode
                                    ? theme.mediaInk
                                    : theme.text
                                font.pixelSize: 15
                                font.bold: parent.currentEpisode
                            }

                            MouseArea {
                                id: episodeNumberMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: appViewModel.openEpisode(index)
                            }
                        }
                    }

                    ListView {
                        id: episodeRail
                        property real episodeCardWidth: Math.max(286, Math.min(350, detailPage.width * 0.285))
                        property bool selectionPositionInitialized: false

                        function revealSelectedEpisode(animated) {
                            var selectedRow = appViewModel.seriesEpisodes.indexOfItemId(detailPage.info.targetId || "")
                            if (selectedRow < 0 || width <= 0 || contentWidth <= 0) {
                                return
                            }

                            var centeredPosition = selectedRow * (episodeCardWidth + spacing)
                                - (width - episodeCardWidth) / 2
                            var maximumPosition = Math.max(0, contentWidth - width)
                            var targetPosition = Math.max(0, Math.min(maximumPosition, centeredPosition))
                            if (!selectionPositionInitialized || !animated) {
                                episodeRailScroll.stop()
                                contentX = targetPosition
                                selectionPositionInitialized = true
                                return
                            }
                            if (Math.abs(contentX - targetPosition) < 1) {
                                return
                            }

                            episodeRailScroll.stop()
                            episodeRailScroll.from = contentX
                            episodeRailScroll.to = targetPosition
                            episodeRailScroll.duration = Math.max(180,
                                Math.min(420, 180 + Math.abs(targetPosition - contentX) * 0.16))
                            episodeRailScroll.start()
                        }

                        Layout.fillWidth: true
                        Layout.preferredHeight: appViewModel.seriesEpisodes.count > 0 ? 244 : 0
                        visible: appViewModel.seriesEpisodes.count > 0
                        orientation: ListView.Horizontal
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 20
                        model: appViewModel.seriesEpisodes
                        clip: true
                        cacheBuffer: episodeCardWidth * 2
                        reuseItems: true

                        onCountChanged: {
                            if (count === 0) {
                                selectionPositionInitialized = false
                            } else {
                                Qt.callLater(function() {
                                    episodeRail.revealSelectedEpisode(false)
                                })
                            }
                        }

                        NumberAnimation {
                            id: episodeRailScroll
                            target: episodeRail
                            property: "contentX"
                            easing.type: Easing.InOutCubic
                        }

                        delegate: DetailEpisodeCard {
                            width: episodeRail.episodeCardWidth
                            height: 228
                            title: model.name
                            episodeLabel: appViewModel.formatSeasonEpisode(model.parentIndexNumber, model.indexNumber)
                            overview: model.overview
                            imageUrl: model.imageUrl
                            progress: model.playedPercentage
                            played: model.played
                            selected: model.itemId === detailPage.info.targetId
                            onActivated: appViewModel.openEpisode(index)
                        }
                    }

                    MutedText {
                        Layout.fillWidth: true
                        visible: appViewModel.seriesSeasons.count === 0 && !appViewModel.loading
                        text: t("details.noSeasons")
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: theme.mediaGutter
                    Layout.rightMargin: theme.mediaGutter
                    Layout.topMargin: 22
                    Layout.bottomMargin: 30
                    spacing: 14

                    SectionHeader {
                        title: t("details.castCrew")
                        subtitle: appViewModel.selectedItemPeopleModel.count > 0 ? "" : t("details.noCast")
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: appViewModel.selectedItemPeopleModel.count > 0 ? 218 : 0
                        visible: appViewModel.selectedItemPeopleModel.count > 0
                        orientation: ListView.Horizontal
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 14
                        model: appViewModel.selectedItemPeopleModel
                        clip: true

                        delegate: PersonCard {
                            width: 128
                            height: 210
                            name: model.name
                            roleName: model.roleName
                            imageUrl: model.imageUrl
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: theme.mediaGutter
                    Layout.rightMargin: theme.mediaGutter
                    Layout.bottomMargin: 20
                    visible: streamRail.count > 0
                    spacing: 14
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        SectionHeader {
                            Layout.fillWidth: true
                            title: t("details.mediaInfo")
                        }
                        DetailAction {
                            visible: streamRail.count > streamRail.columns
                            enabled: !streamRail.atXBeginning
                            implicitWidth: 34
                            implicitHeight: 34
                            text: "‹"
                            hint: t("details.previousStream")
                            onClicked: streamRail.step(-1)
                        }
                        DetailAction {
                            visible: streamRail.count > streamRail.columns
                            enabled: !streamRail.atXEnd
                            implicitWidth: 34
                            implicitHeight: 34
                            text: "›"
                            hint: t("details.nextStream")
                            onClicked: streamRail.step(1)
                        }
                    }
                    ListView {
                        id: streamRail
                        readonly property int columns: Math.max(1, Math.min(count, Math.floor((width + spacing) / 366)))
                        readonly property real cardWidth: Math.min(640, (width + spacing) / columns - spacing)
                        Layout.fillWidth: true
                        Layout.preferredHeight: 90 + (detailPage.info.streamRowCount || 0) * 29
                        orientation: ListView.Horizontal
                        boundsBehavior: Flickable.StopAtBounds
                        snapMode: ListView.SnapToItem
                        spacing: 16
                        clip: true
                        model: detailPage.info.streams || []
                        delegate: StreamInfoCard {
                            width: streamRail.cardWidth
                            height: streamRail.height
                        }
                        function step(direction) {
                            const stride = cardWidth + spacing
                            const index = Math.round((contentX - originX) / stride) + direction
                            const target = Math.max(0, Math.min(index, count - columns))
                            railSlide.stop()
                            if (!appViewModel.pageTransitionsEnabled) {
                                positionViewAtIndex(target, ListView.Beginning)
                                return
                            }
                            railSlide.to = originX + target * stride
                            railSlide.start()
                        }
                        onMovementStarted: railSlide.stop()
                        onCardWidthChanged: railSlide.stop()
                        onModelChanged: railSlide.stop()
                        NumberAnimation {
                            id: railSlide
                            target: streamRail
                            property: "contentX"
                            duration: 240
                            easing.type: Easing.OutCubic
                        }
                    }
                }
            }
        }

        Rectangle {
            anchors.top: parent.top
            width: parent.width
            height: 106
            opacity: Math.min(1, Math.max(0, (detailFlick.contentY - detailHero.height * 0.5) / 96))
            visible: opacity > 0
            gradient: Gradient {
                GradientStop { position: 0.0; color: theme.bg }
                GradientStop { position: 0.56; color: root.withAlpha(theme.bg, 0.97) }
                GradientStop { position: 1.0; color: root.withAlpha(theme.bg, 0) }
            }
        }

        MacTitleBarDragArea {
            width: parent.width
            height: windowHeader.toolbarHeight
            z: 10
        }

        // Emby home-style translucent toolbar pills (shared HeroToolbarButton
        // from the home hero toolbar): back on the left, search + more on the
        // right (see VIBEDOCS/MediaHomeUi.md).
        RowLayout {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.leftMargin: Math.max(theme.mediaGutter, root.macTrafficLightsInset)
            anchors.topMargin: 18
            spacing: 8
            z: 20

            HeroToolbarButton {
                iconText: "\u2190"
                text: t("action.back")
                ToolTip.visible: hovered
                ToolTip.text: t("action.back")
                Accessible.name: t("action.back")
                onClicked: appViewModel.mediaDetailsBack()
            }
        }

        RowLayout {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: 18
            anchors.rightMargin: theme.mediaGutter
            spacing: 8
            z: 20

            HeroToolbarButton {
                id: detailSearchButton
                searchIcon: true
                text: t("search.action")
                ToolTip.visible: hovered
                ToolTip.text: t("search.action")
                Accessible.name: t("search.action")
                onClicked: detailSearchPopup.open()
            }

        }
    }


    component PlayerOverlayWindow: ApplicationWindow {
        font: appViewModel.interfaceFont
    }

    component PlayerPage: Item {
        id: playerPage
        required property Item audioPalette
        readonly property alias coverSample: audioCoverSample
        property bool controlsVisible: true
        property real controlsReveal: 1.0
        property bool exitConfirmVisible: false
        property real exitPositionSeconds: 0
        property bool immersive: root.playerImmersive
        property bool fullscreen: immersive || root.visibility === Window.FullScreen
        readonly property bool traditionalLayout: root.useTraditionalPlayer
        readonly property bool mainVideoVisible: appViewModel.currentView === "player" && root.visible
            && root.visibility !== Window.Minimized && !pip.presented
        readonly property bool controlsPinnedOpen: exitConfirmVisible || trackMenuVisible
            || iptvChannelListVisible || videoInfoVisible || progressSeekDragging || chromeHoverActive
        readonly property bool controlsShouldBeVisible: controlsVisible || exitConfirmVisible
            || trackMenuVisible || iptvChannelListVisible || videoInfoVisible
        readonly property bool chromeWindowActive: mainVideoVisible
            && !appViewModel.webDavAudioPlaybackActive
            && (controlsShouldBeVisible || controlsReveal > 0.005)
        readonly property bool chromeHoverActive: topBackHover.hovered || topTitleHover.hovered
            || topMetricsHover.hovered || bottomChromeHover.hovered || traditionalChromeHover.hovered
        property int topChromeSlidePad: 12
        property int bottomChromeSlidePad: 14
        property int traditionalChromeHeight: 132
        property int topChromeHeight: traditionalLayout ? 1 : 54
        property int topChromeMargin: traditionalLayout ? 0 : 16
        property int bottomChromeHeight: traditionalLayout ? traditionalChromeHeight : 114
        property int bottomChromeMargin: 22
        property bool showRemainingTime: true
        property int mutedPreviousVolume: 75
        readonly property color chromePanelColor: "#cc15161b"
        readonly property color chromeBorderColor: "#29ffffff"
        property bool seekLoadingActive: false
        property bool progressSeekActive: false
        property bool progressSeekDragging: false
        property real progressSeekPosition: 0
        readonly property real displayedPlaybackPosition: progressSeekActive
            ? progressSeekPosition : mpvVideo.position
        property bool rawPlaybackLoading: mpvVideo.loading || mpvVideo.buffering || mpvVideo.seeking || seekLoadingActive
        readonly property bool audioPlaybackLoading: appViewModel.webDavAudioPlaybackActive && rawPlaybackLoading
        readonly property bool audioPaused: mpvVideo.paused
        readonly property real playbackPosition: mpvVideo.position
        readonly property real audioPosition: mpvVideo.position
        readonly property real audioDuration: mpvVideo.duration
        readonly property string audioDisplayTitle: mpvVideo.audioTitle.length > 0
            ? mpvVideo.audioTitle : appViewModel.webDavAudioCurrentName
        readonly property var libraryTrack: appViewModel.navidrome.active
            ? appViewModel.navidrome.queue[appViewModel.webDavAudioCurrentIndex] || ({}) : ({})
        readonly property string audioDisplayArtist: mpvVideo.audioArtist || libraryTrack.artist || ""
        MusicArtwork {
            id: libraryCover
            coverId: playerPage.libraryTrack.cover || ""
        }
        readonly property url audioCoverUrl: mpvVideo.audioCoverUrl.toString() || libraryCover.localUrl
        readonly property string audioMetadataDetails: {
            var parts = []
            const album = [mpvVideo.audioAlbum, libraryTrack.album].find(
                value => value && !/^\[?unknown album\]?$/i.test(value.trim()))
            if (album) parts.push(album)
            if (mpvVideo.audioGenre || libraryTrack.genre) parts.push(mpvVideo.audioGenre || libraryTrack.genre)
            if (mpvVideo.audioDate || libraryTrack.year) parts.push(mpvVideo.audioDate || libraryTrack.year)
            if (mpvVideo.audioTrack.length > 0) parts.push("#" + mpvVideo.audioTrack)
            return parts.join("  \u00B7  ")
        }
        property bool playbackLoadingVisible: false
        property bool videoInfoVisible: false
        property Item infoAnchorItem: null
        property real infoAnchorGlobalX: -1
        property bool infoFromTop: false
        property bool trackMenuVisible: false
        onTrackMenuVisibleChanged: appViewModel.setIptvStreamMenuVisible(trackMenuVisible && trackMenuMode === "iptv")
        onTrackMenuModeChanged: appViewModel.setIptvStreamMenuVisible(trackMenuVisible && trackMenuMode === "iptv")
        property bool iptvChannelListVisible: false
        property string trackMenuMode: "subtitle"
        property Item trackMenuAnchorItem: null
        property real trackMenuAnchorGlobalX: -1
        property real trackMenuAnchorGlobalY: -1
        property var playbackSpeedOptions: [0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0]
        focus: true

        function formatTime(seconds) {
            if (!Number.isFinite(seconds) || seconds <= 0) {
                return "00:00"
            }
            var total = Math.floor(seconds)
            var hours = Math.floor(total / 3600)
            var minutes = Math.floor((total % 3600) / 60)
            var secs = total % 60
            var mm = minutes < 10 ? "0" + minutes : "" + minutes
            var ss = secs < 10 ? "0" + secs : "" + secs
            if (hours > 0) {
                return hours + ":" + mm + ":" + ss
            }
            return mm + ":" + ss
        }

        onControlsShouldBeVisibleChanged: {
            controlsShowAnimation.stop()
            controlsHideAnimation.stop()
            if (controlsShouldBeVisible) {
                if (appViewModel.pageTransitionsEnabled) {
                    controlsShowAnimation.restart()
                } else {
                    controlsReveal = 1.0
                }
            } else {
                if (appViewModel.pageTransitionsEnabled) {
                    controlsHideAnimation.restart()
                } else {
                    controlsReveal = 0.0
                }
            }
        }

        onChromeHoverActiveChanged: {
            if (chromeHoverActive) {
                controlsHideTimer.stop()
            } else if (controlsVisible && !controlsPinnedOpen) {
                controlsHideTimer.restart()
            }
        }

        NumberAnimation {
            id: controlsShowAnimation
            target: playerPage
            property: "controlsReveal"
            to: 1.0
            duration: 240
            easing.type: Easing.OutCubic
        }

        NumberAnimation {
            id: controlsHideAnimation
            target: playerPage
            property: "controlsReveal"
            to: 0.0
            duration: 280
            easing.type: Easing.InOutCubic
        }

        function revealControls() {
            var wasWindowShown = chromeWindowActive
            controlsVisible = true
            // Pointer movement only extends visibility. Raising every native
            // Tool window again changes their stacking order during rendering.
            if (!wasWindowShown) {
                Qt.callLater(raiseChromeWindows)
            }
            if (controlsPinnedOpen) {
                controlsHideTimer.stop()
            } else {
                controlsHideTimer.restart()
            }
        }

        function toggleFullscreen() {
            if (immersive) {
                root.exitPlayerFullscreen()
                controlsVisible = true
            } else {
                root.enterPlayerFullscreen()
                revealControls()
            }
        }

        function openMiniPlayer() {
            closeTrackMenu(false)
            closeIptvChannelList(false)
            closeVideoInfo(false)
            pip.open()
        }

        function requestExitPlayback() {
            closeTrackMenu(false)
            closeIptvChannelList(false)
            closeVideoInfo(false)
            revealControls()
            exitPositionSeconds = mpvVideo.position
            exitConfirmVisible = true
        }

        function confirmExitPlayback() {
            stopCurrentPlayback(exitPositionSeconds)
        }

        function exitPlaybackImmediately() {
            closeTrackMenu(false)
            closeIptvChannelList(false)
            stopCurrentPlayback(mpvVideo.position)
        }

        function stopCurrentPlayback(positionSeconds) {
            appViewModel.reportPlaybackStopped(positionSeconds)
            mpvVideo.stop()
            root.exitPlayerFullscreen()
            exitConfirmVisible = false
            videoInfoVisible = false
            trackMenuVisible = false
            iptvChannelListVisible = false
            appViewModel.closePlayerToDetails()
        }

        function stopAudioPlayback() {
            stopCurrentPlayback(mpvVideo.position)
        }

        function toggleAudioPause() {
            if (audioPlaybackLoading) {
                return
            }
            mpvVideo.togglePause()
            appViewModel.reportPlaybackProgress(mpvVideo.position, mpvVideo.duration, mpvVideo.paused)
        }

        function cancelExitPlayback() {
            exitConfirmVisible = false
            revealControls()
        }

        function beginSeekLoading() {
            seekLoadingActive = true
            playbackLoadingDelay.restart()
            seekLoadingTimeout.restart()
        }

        function beginProgressSeek(position) {
            progressSeekPosition = Math.max(0, Math.min(mpvVideo.duration, position))
            progressSeekActive = true
            progressSeekDragging = true
            revealControls()
        }

        function updateProgressSeek(position) {
            if (!progressSeekDragging) {
                return
            }
            progressSeekPosition = Math.max(0, Math.min(mpvVideo.duration, position))
            revealControls()
        }

        function commitProgressSeek() {
            if (!progressSeekDragging) {
                return
            }
            progressSeekDragging = false
            var target = progressSeekPosition
            if (Math.abs(target - mpvVideo.position) < 0.05) {
                progressSeekActive = false
                return
            }
            mpvVideo.seekAbsolute(target)
            beginSeekLoading()
            appViewModel.reportPlaybackProgress(target, mpvVideo.duration, mpvVideo.paused)
            revealControls()
        }

        function finishSeekLoading() {
            progressSeekActive = false
            progressSeekDragging = false
            if (!seekLoadingActive) {
                return
            }
            seekLoadingActive = false
            seekLoadingTimeout.stop()
            if (!mpvVideo.loading && !mpvVideo.buffering && !mpvVideo.seeking) {
                playbackLoadingDelay.stop()
                playbackLoadingVisible = false
            }
        }

        function handlePlayerKey(event) {
            if (appViewModel.webDavAudioPlaybackActive && event.key === Qt.Key_Right) {
                appViewModel.skipWebDavAudioTrack(1)
                event.accepted = true
                return
            }
            if (appViewModel.webDavAudioPlaybackActive && event.key === Qt.Key_Left) {
                appViewModel.skipWebDavAudioTrack(-1)
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Escape && iptvChannelListVisible) {
                closeIptvChannelList()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape && trackMenuVisible) {
                closeTrackMenu()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape && videoInfoVisible) {
                closeVideoInfo()
                event.accepted = true
            } else if (event.key === Qt.Key_Space) {
                mpvVideo.togglePause()
                appViewModel.reportPlaybackProgress(mpvVideo.position, mpvVideo.duration, mpvVideo.paused)
                playerPage.revealControls()
                event.accepted = true
            } else if (event.key === Qt.Key_Right) {
                mpvVideo.seekRelative(15)
                playerPage.beginSeekLoading()
                appViewModel.reportPlaybackProgress(mpvVideo.position + 15, mpvVideo.duration, mpvVideo.paused)
                playerPage.revealControls()
                event.accepted = true
            } else if (event.key === Qt.Key_Left) {
                mpvVideo.seekRelative(-15)
                playerPage.beginSeekLoading()
                appViewModel.reportPlaybackProgress(Math.max(0, mpvVideo.position - 15), mpvVideo.duration, mpvVideo.paused)
                playerPage.revealControls()
                event.accepted = true
            } else if (event.key === Qt.Key_F) {
                playerPage.toggleFullscreen()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape) {
                if (appViewModel.webDavAudioPlaybackActive) {
                    appViewModel.minimizeWebDavAudioPlayer()
                } else if (playerPage.immersive || root.visibility === Window.FullScreen) {
                    root.exitPlayerFullscreen()
                    playerPage.revealControls()
                } else {
                    playerPage.requestExitPlayback()
                }
                event.accepted = true
            }
        }

        function raiseChromeWindows() {
            if (playerLoadingWindow.visible) {
                playerLoadingWindow.syncLoadingGeometry()
                playerLoadingWindow.raise()
            }
            if (playerTopChromeWindow.visible) {
                playerTopChromeWindow.syncChromeGeometry()
                playerTopChromeWindow.raise()
            }
            if (playerBottomChromeWindow.visible) {
                playerBottomChromeWindow.syncChromeGeometry()
                playerBottomChromeWindow.raise()
            }
            if (playerInfoWindow.visible) {
                playerInfoWindow.syncInfoGeometry()
                playerInfoWindow.raise()
            }
            if (playerTrackMenuWindow.visible) {
                playerTrackMenuWindow.syncTrackMenuGeometry()
                playerTrackMenuWindow.raise()
            }
            if (playerIptvChannelWindow.visible) {
                playerIptvChannelWindow.syncChannelListGeometry()
                playerIptvChannelWindow.raise()
            }
            if (videoOutputNotice.visible) {
                videoOutputNotice.syncPosition()
                videoOutputNotice.raise()
            }
        }

        function playbackLoadingTitle() {
            if (mpvVideo.buffering || playerPage.seekLoadingActive) {
                var progress = mpvVideo.bufferingProgress > 0 && mpvVideo.bufferingProgress < 100
                    ? " " + mpvVideo.bufferingProgress + "%"
                    : ""
                return t("player.buffering") + progress
            }
            if (mpvVideo.seeking) {
                return t("player.seeking")
            }
            return t("player.loading")
        }

        function videoInfoValue(value) {
            return value && value.length > 0 ? value : "--"
        }

        function cacheDurationText(seconds) {
            if (!Number.isFinite(seconds) || seconds < 0) {
                return "--"
            }
            if (seconds < 60) {
                return Math.round(seconds) + "s"
            }
            var minutes = Math.floor(seconds / 60)
            var remaining = Math.round(seconds % 60)
            return minutes + "m " + remaining + "s"
        }

        function liveFrameRateDigits(frameRate) {
            if (!Number.isFinite(frameRate) || frameRate <= 0) {
                return "--"
            }
            return Number(frameRate).toFixed(frameRate >= 100 ? 0 : 1)
        }

        function liveFrameRateText(frameRate) {
            if (!Number.isFinite(frameRate) || frameRate <= 0) {
                return "-- FPS"
            }
            return Number(frameRate).toFixed(frameRate >= 100 ? 0 : 1) + " FPS"
        }

        function networkSpeedParts(bytesPerSecond) {
            if (appViewModel.encryptedRemoteSpeed >= 0)
                bytesPerSecond = appViewModel.encryptedRemoteSpeed
            if (!Number.isFinite(bytesPerSecond) || bytesPerSecond < 0) {
                return { value: "--", unit: "" }
            }
            var formatted = root.formatBytes(bytesPerSecond)
            var idx = formatted.indexOf(" ")
            if (idx > 0) {
                return {
                    value: formatted.slice(0, idx),
                    unit: formatted.slice(idx + 1) + "/s"
                }
            }
            return { value: formatted, unit: "" }
        }

        function networkSpeedText(bytesPerSecond) {
            if (appViewModel.encryptedRemoteSpeed >= 0)
                bytesPerSecond = appViewModel.encryptedRemoteSpeed
            if (!Number.isFinite(bytesPerSecond) || bytesPerSecond < 0) {
                return "--"
            }
            return root.formatBytes(bytesPerSecond) + "/s"
        }

        function playbackMetricsText() {
            return liveFrameRateText(mpvVideo.currentFrameRate)
                + "  \u00B7  " + networkSpeedText(mpvVideo.networkSpeedBytesPerSecond)
        }

        function volumeIconKind() {
            if (mpvVideo.volume <= 0) {
                return "volumeMute"
            }
            if (mpvVideo.volume < 45) {
                return "volumeLow"
            }
            return "volumeHigh"
        }

        function toggleMute() {
            if (mpvVideo.volume > 0) {
                mutedPreviousVolume = mpvVideo.volume
                mpvVideo.setVolume(0)
            } else {
                mpvVideo.setVolume(mutedPreviousVolume > 0 ? mutedPreviousVolume : 75)
            }
            revealControls()
        }

        function mediaEyebrowText() {
            var parts = []
            if (appViewModel.selectedItemSeriesName && appViewModel.selectedItemSeriesName.length > 0
                    && appViewModel.selectedItemSeriesName !== appViewModel.selectedItemName) {
                parts.push(appViewModel.selectedItemSeriesName)
            }
            if (appViewModel.selectedItemSeasonEpisode && appViewModel.selectedItemSeasonEpisode.length > 0) {
                parts.push(appViewModel.selectedItemSeasonEpisode)
            }
            return parts.join("  \u00B7  ")
        }

        function trackMenuIconKind() {
            if (trackMenuMode === "iptv") return "streamQuality"
            if (trackMenuMode === "subtitle") return "subtitles"
            if (trackMenuMode === "speed") return "speed"
            return "audioTrack"
        }

        function openVideoInfo(anchorItem, fromTop) {
            if (videoInfoVisible && infoAnchorItem === anchorItem) {
                closeVideoInfo()
                return
            }
            closeTrackMenu(false)
            closeIptvChannelList(false)
            infoAnchorItem = anchorItem || null
            infoFromTop = !!fromTop
            if (anchorItem) {
                var anchorGlobal = anchorItem.mapToGlobal(anchorItem.width / 2, anchorItem.height / 2)
                infoAnchorGlobalX = anchorGlobal.x
            } else {
                infoAnchorGlobalX = -1
            }
            videoInfoVisible = true
            controlsVisible = true
            controlsHideTimer.stop()
            Qt.callLater(function() {
                playerInfoWindow.beginOpen()
                raiseChromeWindows()
            })
        }

        function closeVideoInfo(restoreControls) {
            if (!videoInfoVisible) {
                return
            }
            playerInfoWindow.beginClose()
            videoInfoVisible = false
            if (restoreControls === false) {
                return
            }
            revealControls()
        }

        function openTrackMenu(mode, anchorItem) {
            if (trackMenuVisible && trackMenuMode === mode) {
                closeTrackMenu()
                return
            }
            closeIptvChannelList(false)
            closeVideoInfo(false)
            trackMenuMode = mode
            trackMenuAnchorItem = anchorItem
            if (anchorItem) {
                var anchorGlobal = anchorItem.mapToGlobal(anchorItem.width / 2, anchorItem.height / 2)
                trackMenuAnchorGlobalX = anchorGlobal.x
                trackMenuAnchorGlobalY = anchorGlobal.y
            } else {
                trackMenuAnchorGlobalX = -1
                trackMenuAnchorGlobalY = -1
            }
            trackMenuVisible = true
            controlsVisible = true
            controlsHideTimer.stop()
            Qt.callLater(function() {
                playerTrackMenuWindow.beginOpen()
                raiseChromeWindows()
            })
        }

        function closeTrackMenu(restoreControls) {
            if (!trackMenuVisible) {
                return
            }
            playerTrackMenuWindow.beginClose()
            trackMenuVisible = false
            if (restoreControls === false) {
                return
            }
            revealControls()
        }

        function selectIptvStream(selectionId) {
            closeTrackMenu()
            appViewModel.switchIptvPlaybackStream(selectionId)
        }

        function loadExternalSubtitle(url) {
            closeTrackMenu(false)
            mpvVideo.loadExternalSubtitle(url)
            revealControls()
        }

        function openIptvChannelList() {
            if (!appViewModel.iptvPlaybackActive) {
                return
            }
            if (iptvChannelListVisible) {
                closeIptvChannelList()
                return
            }
            closeTrackMenu(false)
            videoInfoVisible = false
            iptvChannelListVisible = true
            controlsVisible = true
            controlsHideTimer.stop()
            Qt.callLater(raiseChromeWindows)
            Qt.callLater(positionCurrentIptvChannel)
        }

        function closeIptvChannelList(restoreControls) {
            if (!iptvChannelListVisible) {
                return
            }
            iptvChannelListVisible = false
            if (restoreControls === false) {
                return
            }
            revealControls()
        }

        function positionCurrentIptvChannel() {
            if (!playerIptvChannelList || !appViewModel.iptvChannels) {
                return
            }
            var currentIndex = appViewModel.iptvChannels.indexOfChannelId(appViewModel.currentIptvChannelId)
            if (currentIndex >= 0) {
                playerIptvChannelList.positionViewAtIndex(currentIndex, ListView.Center)
            }
        }

        function trackMenuTitle() {
            if (trackMenuMode === "iptv") return t("iptv.playbackStreams")
            if (trackMenuMode === "subtitle") {
                return t("player.subtitles")
            }
            if (trackMenuMode === "speed") {
                return t("player.speed")
            }
            return t("player.audio")
        }

        function trackMenuHint() {
            if (trackMenuMode === "iptv") return t("iptv.streamCount").arg(appViewModel.iptvPlaybackStreams.length)
            if (trackMenuMode === "subtitle") {
                return mpvVideo.subtitleTracks.count + " " + t("player.tracks")
            }
            if (trackMenuMode === "speed") {
                return t("player.currentSpeed") + " " + speedLabel(mpvVideo.speed)
            }
            return mpvVideo.audioTracks.count + " " + t("player.tracks")
        }

        function speedToSlider(speed) {
            var s = Math.max(0.5, Math.min(5.0, Number.isFinite(speed) ? speed : 1.0))
            if (s <= 2.0) {
                return ((s - 0.5) / 1.5) * 0.6
            }
            if (s <= 3.0) {
                return 0.6 + ((s - 2.0) / 1.0) * 0.2
            }
            return 0.8 + ((s - 3.0) / 2.0) * 0.2
        }

        function sliderToSpeed(position) {
            var t = Math.max(0.0, Math.min(1.0, position))
            var raw = t <= 0.6
                ? 0.5 + (t / 0.6) * 1.5
                : t <= 0.8
                    ? 2.0 + ((t - 0.6) / 0.2) * 1.0
                    : 3.0 + ((t - 0.8) / 0.2) * 2.0
            var snapped = Math.round(raw * 20) / 20
            if (Math.abs(snapped - 1.0) < 0.03) {
                snapped = 1.0
            }
            return Math.max(0.5, Math.min(5.0, snapped))
        }

        function speedLabel(speed) {
            var text = Number(speed).toFixed(2)
            text = text.replace(/0+$/, "")
            text = text.replace(/\.$/, "")
            return text + "x"
        }

        function speedSelected(speed) {
            return Math.abs(mpvVideo.speed - speed) < 0.01
        }

        Component.onCompleted: {
            forceActiveFocus()
            revealControls()
        }

        Connections {
            target: appViewModel
            function onCurrentViewChanged() {
                if (appViewModel.currentView === "player") {
                    playerPage.forceActiveFocus()
                    playerPage.revealControls()
                    if (playerPage.rawPlaybackLoading) {
                        playbackLoadingDelay.restart()
                    }
                } else {
                    if (pip.presented) pip.restore()
                    playerPage.playbackLoadingVisible = false
                    playerPage.seekLoadingActive = false
                    playerPage.progressSeekActive = false
                    playerPage.progressSeekDragging = false
                    playerPage.videoInfoVisible = false
                    playerPage.trackMenuVisible = false
                    playerPage.iptvChannelListVisible = false
                    playbackLoadingDelay.stop()
                    seekLoadingTimeout.stop()
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: !appViewModel.webDavAudioPlaybackActive
            color: "#000000"
        }

        MpvVideoItem {
            id: mpvVideo
            anchors.fill: parent
            volume: appViewModel.playerVolume
            onVolumeChanged: appViewModel.playerVolume = volume
            audioOnly: appViewModel.webDavAudioPlaybackActive
            startPosition: appViewModel.currentPlaybackStartSeconds
            preferredSubtitleStreamIndex: appViewModel.currentPlaybackSubtitleStreamIndex
            httpUsername: appViewModel.playbackHttpUsername
            httpPassword: appViewModel.playbackHttpPassword
            allowInsecureTls: appViewModel.playbackAllowInsecureTls
            localEncryptedPlayback: appViewModel.localEncryptedPlayback
            liveStream: appViewModel.iptvPlaybackActive
            preferVulkanVideoOutput: appViewModel.preferVulkanVideoOutput
            videoOutputMemory: appViewModel.videoOutputMemory
            source: appViewModel.currentPlaybackUrl
            onVideoOutputLearned: function(memory) {
                appViewModel.videoOutputMemory = memory
            }
            onErrorOccurred: function(message) {
                appViewModel.reportPlaybackError(message)
                console.warn(message)
            }
            onNativeWindowUpdated: {
                Qt.callLater(playerPage.raiseChromeWindows)
            }
            onPlaybackNetworkBytes: function(bytesReceived) {
                appViewModel.recordPlaybackNetworkBytes(bytesReceived)
            }
            onVideoInfoChanged: {
                if (appViewModel.iptvPlaybackActive) {
                    appViewModel.reportIptvPlaybackInfo(
                        appViewModel.currentIptvChannelId,
                        videoResolution,
                        videoCodec,
                        videoBitrate)
                }
            }
            onPlaybackRestarted: {
                playerPage.finishSeekLoading()
                appViewModel.reportPlaybackStarted()
            }
            onPlaybackEnded: function(positionSeconds, reachedEnd, failed) {
                appViewModel.reportPlaybackEnded(positionSeconds, reachedEnd, failed)
                appViewModel.advanceWebDavAudioPlayback(reachedEnd, failed)
            }
            onPlaybackStateChanged: {
                if (!appViewModel.webDavAudioPlaybackActive
                        && playerPage.rawPlaybackLoading && appViewModel.currentView === "player") {
                    if (!playerPage.playbackLoadingVisible && !playbackLoadingDelay.running) {
                        playbackLoadingDelay.restart()
                    }
                } else {
                    playbackLoadingDelay.stop()
                    playerPage.playbackLoadingVisible = false
                }
                if (duration > 0 || position > 0) {
                    appViewModel.reportPlaybackStarted()
                }
                appViewModel.reportPlaybackProgress(position, duration, paused)
            }
            Component.onCompleted: {
                play()
            }
        }

        Connections {
            target: appViewModel
            function onIptvStreamReloadRequested() { mpvVideo.play() }
        }

        PictureInPicture {
            id: pip
            objectName: "pictureInPicture"
            title: appViewModel.selectedItemName
            playerWindow: root
            video: mpvVideo
            animationsEnabled: appViewModel.pageTransitionsEnabled
            onRestored: {
                playerPage.forceActiveFocus()
                playerPage.revealControls()
            }
            onStopRequested: {
                pip.restore()
                playerPage.exitPlaybackImmediately()
            }
            onTransferFailed: appViewModel.reportPlaybackError(t("player.windowMoveFailed"))

            controls: Rectangle {
                readonly property bool seeking: playerPage.progressSeekDragging
                gradient: Gradient {
                    GradientStop { position: 0; color: "#b8050609" }
                    GradientStop { position: 0.35; color: "#18050609" }
                    GradientStop { position: 0.62; color: "#18050609" }
                    GradientStop { position: 1; color: "#d9050609" }
                }
                RowLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 10
                    spacing: 6
                    PlayerChromeButton {
                        compact: true
                        iconKind: pip.pinned ? "pinned" : "pin"
                        Accessible.name: pip.pinned ? t("action.unpinPlayer") : t("action.pinPlayer")
                        onClicked: pip.pinned = !pip.pinned
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 3
                        text: pip.title
                        color: "white"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    PlayerChromeButton {
                        compact: true
                        iconKind: "restore"
                        Accessible.name: t("action.restorePlayer")
                        onClicked: pip.restore()
                    }
                    PlayerChromeButton {
                        compact: true
                        iconKind: "close"
                        danger: hovered
                        Accessible.name: t("action.exitPlayback")
                        onClicked: pip.stopRequested()
                    }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: pipTransport.implicitWidth + 12
                    height: pipTransport.implicitHeight + 10
                    radius: height / 2
                    color: "#8009090c"
                    border.color: "#24ffffff"
                    Row {
                        id: pipTransport
                        anchors.centerIn: parent
                        spacing: 8
                        PlayerTransportButton {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: mpvVideo.duration > 0
                            iconKind: "rewind15"
                            Accessible.name: t("action.rewind15")
                            onClicked: mpvVideo.seekRelative(-15)
                        }
                        PlayerTransportButton {
                            primaryAction: true
                            iconKind: mpvVideo.paused ? "play" : "pause"
                            Accessible.name: mpvVideo.paused ? t("action.resume") : t("action.pause")
                            onClicked: mpvVideo.togglePause()
                        }
                        PlayerTransportButton {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: mpvVideo.duration > 0
                            iconKind: "forward15"
                            Accessible.name: t("action.forward15")
                            onClicked: mpvVideo.seekRelative(15)
                        }
                    }
                }
                RowLayout {
                    visible: mpvVideo.duration > 0
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 14
                    spacing: 10
                    Label {
                        color: "#f5f5f7"
                        font.pixelSize: 12
                        text: playerPage.formatTime(playerPage.displayedPlaybackPosition)
                    }
                    ModernSlider {
                        Layout.fillWidth: true
                        onMedia: true
                        fillColor: theme.mediaAccent
                        to: Math.max(1, mpvVideo.duration)
                        value: playerPage.displayedPlaybackPosition
                        onPressedChanged: {
                            if (pressed) playerPage.beginProgressSeek(value)
                            else playerPage.commitProgressSeek()
                        }
                        onMoved: playerPage.updateProgressSeek(value)
                    }
                    Label {
                        color: "#f5f5f7"
                        font.pixelSize: 12
                        text: playerPage.formatTime(mpvVideo.duration)
                    }
                }
            }
        }

        Rectangle {
            id: audioPlayerSurface
            parent: audioMotion.moving ? audioMotion : playerPage
            anchors.fill: parent
            visible: appViewModel.webDavAudioPlaybackActive
            color: root.withAlpha(theme.bg, audioMotion.backdrop)
            z: 2
            property string sidePanel: "queue"
            readonly property bool queueOpen: sidePanel === "queue"
            readonly property bool lyricsOpen: sidePanel === "lyrics" && appViewModel.navidrome.active
            onLyricsOpenChanged: if (!lyricsOpen && sidePanel === "lyrics") sidePanel = "queue"
            readonly property color secondary: root.withAlpha(theme.text, 0.72)
            readonly property color glass: root.withAlpha(theme.surface, darkTheme ? 0.48 : 0.54)
            readonly property color edge: root.withAlpha("#ffffff", darkTheme ? 0.11 : 0.52)
            readonly property real margin: Math.max(22, Math.min(48, width * 0.03))

            AudioBackdrop {
                id: audioBackdrop
                objectName: "audioBackdrop"
                anchors.fill: parent
                opacity: audioMotion.backdrop
                leftTint: playerPage.audioPalette.leftTint
                centerTint: playerPage.audioPalette.centerTint
                rightTint: playerPage.audioPalette.rightTint
            }

            Item {
                id: webDavAudioTopBar
                opacity: audioMotion.controls
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: windowHeader.toolbarHeight
                z: 3
                MacTitleBarDragArea {
                    anchors.fill: parent
                }
                DragHandler {
                    target: null
                    acceptedButtons: Qt.LeftButton
                    enabled: root.usesCustomTitleBar
                    onActiveChanged: {
                        if (active && root.visibility !== Window.FullScreen)
                            windowAppearanceController.startSystemMove()
                    }
                }
                IconButton {
                    id: webDavAudioBackButton
                    anchors.left: parent.left
                    anchors.leftMargin: Math.max(22, root.macTrafficLightsInset)
                    anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: 42
                    implicitHeight: 40
                    text: "\u2190"
                    font.pixelSize: 20
                    Accessible.name: t("action.back")
                    background: Rectangle {
                        radius: 12
                        color: webDavAudioBackButton.hovered ? theme.elevated : audioPlayerSurface.glass
                        border.color: webDavAudioBackButton.visualFocus ? theme.mediaFocus : audioPlayerSurface.edge
                    }
                    onClicked: appViewModel.minimizeWebDavAudioPlayer()
                }
                Label {
                    anchors.left: webDavAudioBackButton.right
                    anchors.leftMargin: 14
                    anchors.right: audioActions.left
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: [appViewModel.currentServerName, appViewModel.webDavCurrentPath].filter(Boolean).join("  ·  ")
                    textFormat: Text.PlainText
                    color: audioPlayerSurface.secondary
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Row {
                    id: audioActions
                    anchors.right: parent.right
                    anchors.rightMargin: root.windowControlsAvailable ? windowControlsPanel.width + 34 : 22
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    AddPlayingSongButton { objectName: "audioAddSong" }
                    AudioPanelButton {
                        surface: audioPlayerSurface
                        objectName: "audioLyricsToggle"
                        panel: "lyrics"
                        glyph: "lyrics"
                        visible: appViewModel.navidrome.active
                    }
                    AudioPanelButton {
                        surface: audioPlayerSurface
                        objectName: "audioQueueToggle"
                        panel: "queue"
                        glyph: "playlists"
                    }
                    ModernButton {
                        id: exitAudio
                        text: t("action.exitPlayback")
                        implicitHeight: 38
                        onClicked: playerPage.exitPlaybackImmediately()
                        background: Rectangle {
                            radius: 11
                            color: exitAudio.hovered ? theme.elevated : audioPlayerSurface.glass
                            border.color: exitAudio.visualFocus ? theme.mediaFocus : audioPlayerSurface.edge
                        }
                    }
                }
            }

            Item {
                id: audioContent
                anchors.fill: parent
                anchors.topMargin: webDavAudioTopBar.height + 12
                anchors.bottomMargin: Math.min(38, parent.height * 0.038)
                anchors.leftMargin: audioPlayerSurface.margin
                anchors.rightMargin: audioPlayerSurface.margin
                readonly property real panelWidth: Math.round(Math.max(306, Math.min(454, width * 0.32)))
                readonly property real lyricsWidth: Math.round(width * 0.48)
                property real reveal: audioPlayerSurface.queueOpen ? 1 : 0
                property real lyricsReveal: audioPlayerSurface.lyricsOpen ? 1 : 0
                Behavior on lyricsReveal {
                    enabled: appViewModel.pageTransitionsEnabled && audioContent.visible
                    NumberAnimation { duration: 310; easing.type: Easing.InOutCubic }
                }
                Behavior on reveal {
                    enabled: appViewModel.pageTransitionsEnabled && audioContent.visible
                    NumberAnimation { duration: 310; easing.type: Easing.InOutCubic }
                }

                Column {
                    id: audioNowPlaying
                    readonly property real area: audioContent.width - (audioContent.panelWidth + audioPlayerSurface.margin) * audioContent.reveal
                        - (audioContent.lyricsWidth + audioPlayerSurface.margin) * audioContent.lyricsReveal
                    readonly property real artworkSize: Math.floor(Math.min(width, audioContent.height - audioControls.height - spacing))
                    width: Math.min(area - 24, Math.max(436, Math.min(620, audioContent.height * 0.74)))
                    x: Math.round((area - width) / 2)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: audioContent.height < 600 ? 17 : 24

                    Item {
                        id: audioCoverFrame
                        objectName: "audioCoverFrame"
                        width: Math.max(1, audioNowPlaying.artworkSize)
                        height: width
                        anchors.horizontalCenter: parent.horizontalCenter
                        readonly property real corner: Math.max(Math.round(Math.min(24, width * 0.055)),
                            audioMotion.moving ? 13 / scale : 0)
                        property real restingScale: playerPage.audioPaused && !playerPage.audioPlaybackLoading ? 0.955 : 1
                        Behavior on restingScale {
                            enabled: appViewModel.pageTransitionsEnabled
                            NumberAnimation { duration: 350; easing.type: Easing.OutCubic }
                        }
                        // Transform the original cover, keeping the mask texture at
                        // its final resolution and following a user-positioned card.
                        readonly property real travelLeft: audioMotion.moving ? 1 - audioMotion.sleeve : 0
                        scale: travelLeft > 0
                            ? restingScale + (webDavAudioMiniPlayer.coverSample.width / width - restingScale) * travelLeft
                            : restingScale
                        transform: Translate {
                            readonly property point offset: {
                                const remaining = audioCoverFrame.travelLeft
                                if (remaining <= 0) return Qt.point(0, 0)
                                const mini = webDavAudioMiniPlayer.coverSample
                                const center = mini.mapToItem(audioNowPlaying, mini.width / 2, mini.height / 2)
                                return Qt.point((center.x - audioCoverFrame.x - audioCoverFrame.width / 2) * remaining,
                                                (center.y - audioCoverFrame.y - audioCoverFrame.height / 2) * remaining)
                            }
                            x: offset.x
                            y: offset.y
                        }

                        // A soft shadow below the sleeve without a full-window blur layer.
                        Repeater {
                            model: 10
                            delegate: Rectangle {
                                required property int index
                                anchors.fill: parent
                                anchors.margins: -index * 1.6
                                transform: Translate { y: 6 + index * 0.6 }
                                radius: audioCoverFrame.corner + index * 2
                                color: Qt.rgba(0, 0, 0, (darkTheme ? 0.068 : 0.039) * (1 - index / 10))
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: !audioCoverImage.visible
                            radius: audioCoverFrame.corner
                            color: theme.elevated
                            Label {
                                anchors.centerIn: parent
                                text: "\u266B"
                                font.pixelSize: parent.width * 0.32
                                color: theme.subtle
                            }
                        }
                        Item {
                            id: audioCoverSample
                            anchors.fill: parent
                            readonly property url source: playerPage.audioCoverUrl
                            readonly property int status: audioCoverImage.imageStatus
                            PosterImage {
                                id: audioCoverImage
                                objectName: "audioCoverImage"
                                anchors.fill: parent
                                imageUrl: audioCoverSample.source.toString()
                                radius: audioCoverFrame.corner
                                hasOverlayBorder: true
                                visible: imageStatus === Image.Ready
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            radius: audioCoverFrame.corner
                            color: "transparent"
                            border.color: root.withAlpha(theme.text, 0.10)
                        }

                        // Carry the compact caption beside the moving sleeve. Keep
                        // type readable as the sleeve scales up to the full artwork.
                        Column {
                            visible: audioMotion.moving && opacity > 0
                            opacity: audioMotion.phase(0, 0.14) * (1 - audioMotion.phase(0.46, 0.73))
                            transformOrigin: Item.Left
                            scale: (1 + 0.35 * audioMotion.expansion) / audioCoverFrame.scale
                            x: parent.width + 14 * scale
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(244, webDavAudioMiniPlayer.width - 206)
                            spacing: 3
                            Label {
                                width: parent.width
                                text: playerPage.audioDisplayTitle
                                textFormat: Text.PlainText
                                font.pixelSize: 16
                                font.bold: true
                                color: theme.text
                                elide: Text.ElideRight
                            }
                            Label {
                                width: parent.width
                                text: playerPage.audioDisplayArtist || appViewModel.currentServerName
                                textFormat: Text.PlainText
                                font.pixelSize: 13
                                color: audioPlayerSurface.secondary
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Column {
                        id: audioControls
                        opacity: audioMotion.controls
                        transform: Translate { y: 36 * (1 - audioMotion.controls) }
                        width: parent.width
                        spacing: 7
                        Label {
                            width: parent.width
                            text: playerPage.audioDisplayTitle
                            textFormat: Text.PlainText
                            font.pixelSize: audioContent.height < 600 ? 24 : 29
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            color: theme.text
                            elide: Text.ElideRight
                        }
                        Label {
                            width: parent.width
                            text: [playerPage.audioDisplayArtist, playerPage.audioMetadataDetails].filter(Boolean).join("  ·  ")
                            textFormat: Text.PlainText
                            visible: text.length > 0
                            font.pixelSize: 15
                            font.weight: Font.Medium
                            horizontalAlignment: Text.AlignHCenter
                            color: audioPlayerSurface.secondary
                            elide: Text.ElideRight
                        }
                        Item {
                            width: parent.width
                            height: 45
                            ModernSlider {
                                id: audioProgressSlider
                                anchors.left: parent.left
                                anchors.right: parent.right
                                y: 5
                                fillColor: theme.text
                                compactHandle: true
                                from: 0
                                to: Math.max(1, mpvVideo.duration)
                                value: playerPage.displayedPlaybackPosition
                                onPressedChanged: {
                                    if (pressed) playerPage.beginProgressSeek(value)
                                    else playerPage.commitProgressSeek()
                                }
                                onMoved: playerPage.updateProgressSeek(value)
                            }
                            Label {
                                anchors.left: parent.left
                                anchors.bottom: parent.bottom
                                text: playerPage.formatTime(playerPage.displayedPlaybackPosition)
                                font.pixelSize: 12
                                color: audioPlayerSurface.secondary
                            }
                            Label {
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                text: playerPage.formatTime(mpvVideo.duration)
                                font.pixelSize: 12
                                color: audioPlayerSurface.secondary
                            }
                        }
                        RowLayout {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 23
                            AudioTransportButton {
                                artworkStyle: true
                                iconKind: "previous"
                                enabled: appViewModel.webDavAudioQueueCount > 1
                                    && (appViewModel.webDavAudioRepeatMode === "all"
                                        || appViewModel.webDavAudioCurrentIndex > 0)
                                Accessible.name: t("action.previous")
                                onClicked: appViewModel.skipWebDavAudioTrack(-1)
                            }
                            AudioTransportButton {
                                artworkStyle: true
                                loading: playerPage.audioPlaybackLoading
                                iconKind: playerPage.audioPaused ? "play" : "pause"
                                primaryAction: true
                                Accessible.name: loading ? t("player.loading")
                                    : playerPage.audioPaused ? t("action.resume") : t("action.pause")
                                onClicked: playerPage.toggleAudioPause()
                            }
                            AudioTransportButton {
                                artworkStyle: true
                                iconKind: "next"
                                enabled: appViewModel.webDavAudioQueueCount > 1
                                    && (appViewModel.webDavAudioRepeatMode === "all"
                                        || appViewModel.webDavAudioCurrentIndex + 1 < appViewModel.webDavAudioQueueCount)
                                Accessible.name: t("action.next")
                                onClicked: appViewModel.skipWebDavAudioTrack(1)
                            }
                        }
                        RowLayout {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width * 0.65
                            spacing: 8
                            AudioControlIcon {
                                Layout.preferredWidth: 20
                                Layout.preferredHeight: 20
                                iconColor: audioPlayerSurface.secondary
                                kind: "quiet"
                            }
                            ModernSlider {
                                Layout.fillWidth: true
                                Accessible.name: t("player.volume")
                                fillColor: audioPlayerSurface.secondary
                                compactHandle: true
                                from: 0
                                to: 100
                                value: mpvVideo.volume
                                onMoved: mpvVideo.setVolume(value)
                                ToolTip.visible: pressed
                                ToolTip.text: Math.round(value) + "%"
                            }
                            AudioControlIcon {
                                Layout.preferredWidth: 20
                                Layout.preferredHeight: 20
                                iconColor: audioPlayerSurface.secondary
                                kind: "loud"
                            }
                        }
                    }
                }

                AudioLyrics {
                    objectName: "audioLyricsPanel"
                    width: audioContent.lyricsWidth
                    height: parent.height
                    x: parent.width - width + (1 - opacity) * 48
                    opacity: audioContent.lyricsReveal * audioMotion.controls
                    visible: opacity > 0
                    enabled: audioPlayerSurface.lyricsOpen
                    position: playerPage.displayedPlaybackPosition
                    onSeekRequested: seconds => {
                        if (seconds < 0 || mpvVideo.duration <= 0 || seconds > mpvVideo.duration) return
                        playerPage.beginProgressSeek(seconds)
                        playerPage.commitProgressSeek()
                    }
                }

                Rectangle {
                    id: audioQueuePanel
                    objectName: "audioQueuePanel"
                    width: audioContent.panelWidth
                    height: parent.height
                    x: parent.width - width + (1 - opacity) * 48
                    opacity: audioContent.reveal * audioMotion.controls
                    visible: opacity > 0
                    enabled: audioPlayerSurface.queueOpen
                    radius: 23
                    color: audioPlayerSurface.glass
                    border.color: audioPlayerSurface.edge

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 12
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: 10
                            Label {
                                Layout.fillWidth: true
                                text: t("music.queue")
                                font.pixelSize: 21
                                font.bold: true
                                color: theme.text
                            }
                            Label {
                                text: t("music.trackCount").arg(appViewModel.webDavAudioQueueCount)
                                font.pixelSize: 13
                                color: audioPlayerSurface.secondary
                            }
                        }

                        ListView {
                            id: audioQueueList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 3
                            boundsBehavior: Flickable.StopAtBounds
                            model: !appViewModel.webDavAudioPlaybackActive ? null
                                : appViewModel.navidrome.active ? appViewModel.navidrome.queue : appViewModel.webDavAudioQueue
                            currentIndex: appViewModel.webDavAudioCurrentIndex
                            onCurrentIndexChanged: {
                                if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                            }
                            ScrollBar.vertical: ScrollBar {}
                            delegate: Button {
                                id: audioQueueRow
                                required property int index
                                required property var model
                                readonly property var track: appViewModel.navidrome.active ? model.modelData : null
                                readonly property bool current: index === appViewModel.webDavAudioCurrentIndex
                                readonly property string artist: current && playerPage.audioDisplayArtist
                                    ? playerPage.audioDisplayArtist : track ? track.artist : ""
                                width: audioQueueList.width
                                height: 68
                                padding: 10
                                hoverEnabled: true
                                text: current ? playerPage.audioDisplayTitle : track ? track.name : model.name || ""
                                Accessible.name: text + (current ? " " + t("music.nowPlaying") : "")
                                onClicked: appViewModel.startWebDavAudioPlayback(index)

                                background: Rectangle {
                                    radius: 13
                                    color: audioQueueRow.current ? root.withAlpha(theme.text, darkTheme ? 0.14 : 0.095)
                                        : audioQueueRow.hovered ? root.withAlpha(theme.text, 0.055) : "transparent"
                                    border.color: audioQueueRow.visualFocus ? theme.mediaFocus : "transparent"
                                    Behavior on color { ColorAnimation { duration: 150 } }
                                }

                                contentItem: RowLayout {
                                    spacing: 11
                                    Rectangle {
                                        Layout.preferredWidth: 46
                                        Layout.preferredHeight: 46
                                        radius: 8
                                        color: root.withAlpha(theme.text, 0.07)
                                        MusicArtwork {
                                            id: queueArt
                                            coverId: audioQueueRow.visible && audioQueueRow.track && !audioQueueRow.current
                                                ? audioQueueRow.track.cover || "" : ""
                                        }
                                        PosterImage {
                                            id: queueImage
                                            anchors.fill: parent
                                            radius: 8
                                            hasOverlayBorder: true
                                            imageUrl: audioQueueRow.current ? playerPage.audioCoverUrl.toString() : queueArt.localUrl
                                            visible: imageStatus === Image.Ready
                                        }
                                        Label {
                                            anchors.centerIn: parent
                                            visible: !queueImage.visible && !audioQueueRow.current
                                            text: String(audioQueueRow.index + 1).padStart(2, "0")
                                            color: audioPlayerSurface.secondary
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                        }
                                        Rectangle {
                                            anchors.fill: parent
                                            radius: 8
                                            color: "#77000000"
                                            visible: audioQueueRow.current
                                            MusicNavIcon {
                                                anchors.centerIn: parent
                                                width: 23
                                                height: 23
                                                kind: "frequent"
                                                ink: "#ffffff"
                                                visible: !playerPage.audioPaused
                                            }
                                            AudioControlIcon {
                                                anchors.centerIn: parent
                                                width: 34
                                                height: 34
                                                kind: "pause"
                                                iconColor: "#ffffff"
                                                visible: playerPage.audioPaused
                                            }
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 3
                                        Label {
                                            Layout.fillWidth: true
                                            text: audioQueueRow.text
                                            textFormat: Text.PlainText
                                            color: theme.text
                                            font.pixelSize: 14
                                            font.weight: audioQueueRow.current ? Font.Bold : Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: audioQueueRow.artist || (!audioQueueRow.track && audioQueueRow.model.bytes >= 0
                                                ? root.formatBytes(audioQueueRow.model.bytes) : "")
                                            textFormat: Text.PlainText
                                            visible: text.length > 0
                                            color: audioPlayerSurface.secondary
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }
                                    }
                                    Label {
                                        readonly property real seconds: audioQueueRow.track ? audioQueueRow.track.duration
                                            : audioQueueRow.current ? mpvVideo.duration : 0
                                        visible: seconds > 0
                                        text: root.formatPlaybackTime(seconds)
                                        color: audioPlayerSurface.secondary
                                        font.pixelSize: 12
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.leftMargin: 10
                            Layout.rightMargin: 10
                            implicitHeight: 1
                            color: root.withAlpha(theme.text, 0.10)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 10
                            Layout.rightMargin: 7
                            Layout.bottomMargin: 5
                            Label {
                                Layout.fillWidth: true
                                text: t(appViewModel.webDavAudioRepeatMode === "one" ? "webdav.repeatOne"
                                    : appViewModel.webDavAudioRepeatMode === "all" ? "webdav.repeatAll" : "webdav.repeatOff")
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: audioPlayerSurface.secondary
                                elide: Text.ElideRight
                            }
                            AudioRepeatModeSwitch {}
                        }
                    }
                }
            }
        }

        MouseArea {
            id: videoPointerArea
            anchors.fill: mpvVideo
            visible: !appViewModel.webDavAudioPlaybackActive
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: playerPage.controlsShouldBeVisible ? Qt.ArrowCursor : Qt.BlankCursor
            property real lastPointerX: -1
            property real lastPointerY: -1
            onPositionChanged: function(mouse) {
                var movedEnough = lastPointerX < 0
                    || Math.abs(mouse.x - lastPointerX) + Math.abs(mouse.y - lastPointerY) >= 2
                lastPointerX = mouse.x
                lastPointerY = mouse.y
                if (playerPage.controlsVisible || movedEnough) {
                    playerPage.revealControls()
                }
            }
            onExited: {
                lastPointerX = -1
                lastPointerY = -1
            }
            onClicked: {
                playerPage.closeTrackMenu(false)
                playerPage.closeIptvChannelList(false)
                playerPage.closeVideoInfo(false)
                playerPage.revealControls()
            }
            onDoubleClicked: {
                playerPage.toggleFullscreen()
            }
        }

        Item {
            id: embyPlayerWindowDragZone
            x: 0
            y: 0
            width: playerPage.width
            height: Math.min(72, playerPage.height)
            visible: root.usesCustomTitleBar
                && appViewModel.serviceType === "Emby"
                && appViewModel.currentView === "player"
                && !playerPage.immersive

            DragHandler {
                id: embyPlayerWindowDrag
                target: null
                acceptedButtons: Qt.LeftButton
                onActiveChanged: {
                    if (active && root.visibility !== Window.FullScreen) {
                        windowAppearanceController.startSystemMove()
                    }
                }
            }
        }

        Keys.onPressed: function(event) {
            playerPage.handlePlayerKey(event)
        }

        Timer {
            id: controlsHideTimer
            interval: 2800
            repeat: false
            onTriggered: if (!playerPage.controlsPinnedOpen) playerPage.controlsVisible = false
        }

        Timer {
            id: playbackProgressTimer
            interval: 15000
            running: appViewModel.currentView === "player"
            repeat: true
            onTriggered: appViewModel.reportPlaybackProgress(mpvVideo.position, mpvVideo.duration, mpvVideo.paused)
        }

        Timer {
            id: playbackLoadingDelay
            interval: 300
            repeat: false
            onTriggered: {
                playerPage.playbackLoadingVisible = !appViewModel.webDavAudioPlaybackActive
                    && playerPage.rawPlaybackLoading && appViewModel.currentView === "player"
                if (playerPage.playbackLoadingVisible) {
                    Qt.callLater(playerPage.raiseChromeWindows)
                }
            }
        }

        Timer {
            id: seekLoadingTimeout
            interval: 15000
            repeat: false
            onTriggered: playerPage.finishSeekLoading()
        }

        PlayerOverlayWindow {
            id: playerLoadingWindow
            color: "transparent"
            flags: Qt.FramelessWindowHint | Qt.Tool | Qt.WindowTransparentForInput
            transientParent: root
            visible: playerPage.mainVideoVisible
                && !appViewModel.webDavAudioPlaybackActive && playerPage.playbackLoadingVisible

            function syncLoadingGeometry() {
                if (playerPage.width <= 0 || playerPage.height <= 0) {
                    return
                }
                var origin = playerPage.mapToGlobal(0, 0)
                x = Math.round(origin.x)
                y = Math.round(origin.y)
                width = Math.max(1, Math.round(playerPage.width))
                height = Math.max(1, Math.round(playerPage.height))
            }

            onVisibleChanged: {
                syncLoadingGeometry()
                if (visible) {
                    raise()
                }
            }

            Component.onCompleted: syncLoadingGeometry()

            Connections {
                target: root
                function onXChanged() { playerLoadingWindow.syncLoadingGeometry() }
                function onYChanged() { playerLoadingWindow.syncLoadingGeometry() }
                function onWidthChanged() { playerLoadingWindow.syncLoadingGeometry() }
                function onHeightChanged() { playerLoadingWindow.syncLoadingGeometry() }
                function onVisibilityChanged() { playerLoadingWindow.syncLoadingGeometry() }
                function onPlayerImmersiveChanged() { playerLoadingWindow.syncLoadingGeometry() }
            }

            Connections {
                target: playerPage
                function onWidthChanged() { playerLoadingWindow.syncLoadingGeometry() }
                function onHeightChanged() { playerLoadingWindow.syncLoadingGeometry() }
            }

            Item {
                anchors.fill: parent

                PlayerGlassPanel {
                    id: playbackLoadingCard
                    readonly property bool determinateProgress: mpvVideo.buffering
                        && mpvVideo.bufferingProgress > 0 && mpvVideo.bufferingProgress < 100
                    readonly property real normalizedProgress: Math.max(0,
                        Math.min(1, mpvVideo.bufferingProgress / 100))

                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 320)
                    height: 76
                    cornerRadius: 20
                    surfaceOpacity: 0.84
                    opacity: playerLoadingWindow.visible ? 1 : 0
                    scale: playerLoadingWindow.visible ? 1 : 0.96

                    Behavior on opacity {
                        NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                    }
                    Behavior on scale {
                        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        anchors.topMargin: 12
                        anchors.bottomMargin: 12
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ThumbnailLoadingIcon {
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                                iconSize: 28
                                running: playerLoadingWindow.visible
                                accentColor: "#ffffff"
                                backgroundVisible: false
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: playerPage.playbackLoadingTitle()
                                    color: "#ffffff"
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: mpvVideo.buffering
                                        ? playerPage.networkSpeedText(mpvVideo.networkSpeedBytesPerSecond)
                                        : (appViewModel.selectedItemName.length > 0
                                            ? appViewModel.selectedItemName : t("player.networkHint"))
                                    color: "#b8ffffff"
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                }
                            }

                            Label {
                                visible: playbackLoadingCard.determinateProgress
                                text: Math.round(mpvVideo.bufferingProgress) + "%"
                                color: "#f5f5f7"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                        }

                        Rectangle {
                            id: playbackLoadingTrack
                            Layout.fillWidth: true
                            Layout.preferredHeight: 3
                            radius: 1.5
                            color: "#26ffffff"
                            clip: true

                            Rectangle {
                                visible: playbackLoadingCard.determinateProgress
                                x: 0
                                width: playbackLoadingTrack.width * playbackLoadingCard.normalizedProgress
                                height: parent.height
                                radius: parent.radius
                                color: "#ffffff"
                            }

                            Rectangle {
                                id: playbackLoadingSweep
                                visible: !playbackLoadingCard.determinateProgress
                                x: 0
                                width: Math.max(48, playbackLoadingTrack.width * 0.28)
                                height: parent.height
                                radius: parent.radius
                                color: "#e6ffffff"

                                NumberAnimation on x {
                                    running: playerLoadingWindow.visible
                                        && !playbackLoadingCard.determinateProgress
                                    from: -playbackLoadingSweep.width
                                    to: playbackLoadingTrack.width
                                    duration: 1100
                                    loops: Animation.Infinite
                                    easing.type: Easing.InOutSine
                                }
                            }
                        }
                    }
                }
            }
        }

        PlayerOverlayWindow {
            id: videoOutputNotice
            objectName: "videoOutputNotice"
            color: "transparent"
            // Informational only: the switch already happened automatically,
            // so the notice must not take keyboard focus from the player.
            flags: Qt.FramelessWindowHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
            transientParent: root
            visible: playerPage.mainVideoVisible && !playerPage.exitConfirmVisible
                && mpvVideo.videoOutputNoticeKind.length > 0
            width: Math.max(1, Math.min(420, playerPage.width - 32))
            height: videoOutputNoticeText.implicitHeight + 28

            function syncPosition() {
                if (!visible) return
                var origin = playerPage.mapToGlobal((playerPage.width - width) / 2, 72)
                x = Math.round(origin.x)
                y = Math.round(origin.y)
            }

            onVisibleChanged: {
                if (visible) {
                    syncPosition()
                    raise()
                    videoOutputNoticeTimer.restart()
                } else {
                    videoOutputNoticeTimer.stop()
                }
            }
            onWidthChanged: syncPosition()
            onHeightChanged: syncPosition()
            onClosing: mpvVideo.dismissVideoOutputNotice()

            Timer {
                id: videoOutputNoticeTimer
                interval: 5000
                onTriggered: mpvVideo.dismissVideoOutputNotice()
            }

            Connections {
                target: mpvVideo
                function onVideoOutputNoticeChanged() {
                    if (videoOutputNotice.visible) videoOutputNoticeTimer.restart()
                }
            }

            Connections {
                target: root
                function onXChanged() { videoOutputNotice.syncPosition() }
                function onYChanged() { videoOutputNotice.syncPosition() }
            }

            Connections {
                target: playerPage
                function onWidthChanged() { videoOutputNotice.syncPosition() }
                function onHeightChanged() { videoOutputNotice.syncPosition() }
            }

            PlayerGlassPanel {
                anchors.fill: parent
                cornerRadius: 16
                surfaceOpacity: 0.88

                BodyText {
                    id: videoOutputNoticeText
                    anchors.fill: parent
                    anchors.margins: 14
                    color: "#f5f5f7"
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                    text: (mpvVideo.videoOutputNoticeKind === "restored"
                           ? t("player.videoOutputRestored")
                           : t("player.videoOutputSwitched")).arg(mpvVideo.videoOutputNoticeBackend)
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: mpvVideo.dismissVideoOutputNotice()
                }
            }
        }

        PlayerOverlayWindow {
            id: playerInfoWindow
            color: "transparent"
            flags: Qt.FramelessWindowHint | Qt.Tool
            transientParent: root
            property bool closing: false
            visible: playerPage.mainVideoVisible && (playerPage.videoInfoVisible || closing)

            function beginOpen() {
                if (!visible) {
                    return
                }
                closing = false
                infoCloseAnimation.stop()
                infoOpenAnimation.restart()
            }

            function beginClose() {
                if (!visible || closing) {
                    return
                }
                closing = true
                infoOpenAnimation.stop()
                infoCloseAnimation.restart()
            }

            function syncInfoGeometry() {
                if (playerPage.width <= 0 || playerPage.height <= 0) {
                    return
                }
                var panelWidth = Math.min(352, Math.max(300, playerPage.width - 48))
                var panelHeight = 324
                var margin = 20
                var minimumY = playerPage.topChromeMargin + playerPage.topChromeHeight + 12
                var menuBottom = playerPage.height - playerPage.bottomChromeHeight
                    - playerPage.bottomChromeMargin - 12
                panelHeight = Math.min(panelHeight, Math.max(180, menuBottom - minimumY))
                var playerOrigin = playerPage.mapToGlobal(0, 0)
                var localX = playerPage.width - panelWidth - margin
                if (playerPage.infoAnchorItem) {
                    var anchorGlobal = playerPage.infoAnchorItem.mapToGlobal(
                        playerPage.infoAnchorItem.width / 2,
                        playerPage.infoAnchorItem.height / 2)
                    playerPage.infoAnchorGlobalX = anchorGlobal.x
                    localX = playerPage.infoAnchorGlobalX - playerOrigin.x - panelWidth / 2
                } else if (playerPage.infoAnchorGlobalX >= 0) {
                    localX = playerPage.infoAnchorGlobalX - playerOrigin.x - panelWidth / 2
                }
                localX = Math.max(margin, Math.min(localX, playerPage.width - panelWidth - margin))
                var localY = playerPage.infoFromTop
                    ? Math.min(Math.max(margin, menuBottom - panelHeight), minimumY)
                    : Math.max(minimumY, menuBottom - panelHeight)
                x = Math.round(playerOrigin.x + localX)
                y = Math.round(playerOrigin.y + localY)
                width = Math.round(panelWidth)
                height = Math.round(panelHeight)
            }

            onVisibleChanged: {
                if (visible) {
                    syncInfoGeometry()
                    raise()
                    playerInfoRoot.forceActiveFocus()
                } else {
                    closing = false
                    infoOpenAnimation.stop()
                    infoCloseAnimation.stop()
                    playerInfoRoot.revealProgress = 0
                }
            }

            Component.onCompleted: syncInfoGeometry()

            Connections {
                target: root
                function onXChanged() { playerInfoWindow.syncInfoGeometry() }
                function onYChanged() { playerInfoWindow.syncInfoGeometry() }
                function onWidthChanged() { playerInfoWindow.syncInfoGeometry() }
                function onHeightChanged() { playerInfoWindow.syncInfoGeometry() }
                function onVisibilityChanged() { playerInfoWindow.syncInfoGeometry() }
                function onPlayerImmersiveChanged() { playerInfoWindow.syncInfoGeometry() }
            }

            Connections {
                target: playerPage
                function onWidthChanged() { playerInfoWindow.syncInfoGeometry() }
                function onHeightChanged() { playerInfoWindow.syncInfoGeometry() }
                function onTopChromeHeightChanged() { playerInfoWindow.syncInfoGeometry() }
                function onBottomChromeHeightChanged() { playerInfoWindow.syncInfoGeometry() }
                function onInfoAnchorItemChanged() { playerInfoWindow.syncInfoGeometry() }
                function onInfoFromTopChanged() { playerInfoWindow.syncInfoGeometry() }
            }

            NumberAnimation {
                id: infoOpenAnimation
                target: playerInfoRoot
                property: "revealProgress"
                to: 1
                duration: 210
                easing.type: Easing.OutCubic
            }

            NumberAnimation {
                id: infoCloseAnimation
                target: playerInfoRoot
                property: "revealProgress"
                to: 0
                duration: 160
                easing.type: Easing.InCubic
                onStopped: {
                    if (!playerPage.videoInfoVisible) {
                        playerInfoWindow.closing = false
                    }
                }
            }

            Item {
                id: infoRevealViewport
                anchors.left: parent.left
                anchors.right: parent.right
                y: playerPage.infoFromTop ? 0 : parent.height - height
                height: Math.max(1, parent.height * playerInfoRoot.revealProgress)
                clip: true

                PlayerGlassPanel {
                    id: playerInfoRoot
                    width: playerInfoWindow.width
                    height: playerInfoWindow.height
                    y: playerPage.infoFromTop ? 0 : parent.height - height
                    property real revealProgress: 0
                    focus: true
                    cornerRadius: 18
                    surfaceOpacity: 0.88
                    opacity: Math.min(1, revealProgress * 1.5)

                    transform: Scale {
                        origin.x: playerPage.infoAnchorGlobalX >= 0
                            ? Math.max(0, Math.min(playerInfoRoot.width,
                                playerPage.infoAnchorGlobalX - playerInfoWindow.x))
                            : playerInfoRoot.width / 2
                        origin.y: playerPage.infoFromTop ? 0 : playerInfoRoot.height
                        xScale: 0.88 + playerInfoRoot.revealProgress * 0.12
                        yScale: 0.92 + playerInfoRoot.revealProgress * 0.08
                    }

                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_Escape) {
                            playerPage.closeVideoInfo()
                            event.accepted = true
                        } else {
                            playerPage.handlePlayerKey(event)
                        }
                    }

                    HoverHandler {
                        onHoveredChanged: if (hovered) playerPage.revealControls()
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            PlayerVectorIcon {
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                                kind: "info"
                                iconColor: "#ebffffff"
                            }

                            Label {
                                Layout.fillWidth: true
                                text: t("player.videoInfo")
                                color: "#ffffff"
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            PlayerChromeButton {
                                id: closeInfoButton
                                compact: true
                                iconOnly: true
                                glassRest: true
                                iconKind: "close"
                                Accessible.name: t("action.dismiss")
                                onClicked: playerPage.closeVideoInfo()
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Repeater {
                                model: [
                                    playerPage.videoInfoValue(mpvVideo.videoResolution),
                                    playerPage.videoInfoValue(mpvVideo.videoCodec).toUpperCase(),
                                    playerPage.videoInfoValue(mpvVideo.videoFrameRate)
                                ]
                                delegate: Rectangle {
                                    required property string modelData
                                    visible: modelData !== "--"
                                    implicitWidth: specBadgeLabel.implicitWidth + 16
                                    implicitHeight: 24
                                    radius: 7
                                    color: "#1cffffff"
                                    border.width: 1
                                    border.color: "#22ffffff"

                                    Label {
                                        id: specBadgeLabel
                                        anchors.centerIn: parent
                                        text: parent.modelData
                                        color: "#f5f5f7"
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                            Item { Layout.fillWidth: true }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#1fffffff"
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 16
                            rowSpacing: 9

                            MutedText {
                                text: t("player.resolution")
                                color: "#a8ffffff"
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: playerPage.videoInfoValue(mpvVideo.videoResolution)
                                color: "#ffffff"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }

                            MutedText {
                                text: t("player.codec")
                                color: "#a8ffffff"
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: playerPage.videoInfoValue(mpvVideo.videoCodec)
                                color: "#ffffff"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }

                            MutedText {
                                text: t("player.sourceFrameRate")
                                color: "#a8ffffff"
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: playerPage.videoInfoValue(mpvVideo.videoFrameRate)
                                color: "#ffffff"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }

                            MutedText {
                                text: t("player.frameRate")
                                color: "#a8ffffff"
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: playerPage.liveFrameRateText(mpvVideo.currentFrameRate)
                                color: "#ffffff"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }

                            MutedText {
                                text: t("player.networkSpeed")
                                color: "#a8ffffff"
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: playerPage.networkSpeedText(mpvVideo.networkSpeedBytesPerSecond)
                                color: "#ffffff"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }

                            MutedText {
                                text: t("player.bitrate")
                                color: "#a8ffffff"
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: playerPage.videoInfoValue(mpvVideo.videoBitrate)
                                color: "#ffffff"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }

                            MutedText {
                                text: t("player.cacheDuration")
                                color: "#a8ffffff"
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: playerPage.cacheDurationText(mpvVideo.cacheDurationSeconds)
                                color: "#ffffff"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }
                        }

                        MutedText {
                            Layout.fillWidth: true
                            text: t("player.infoHint")
                            color: "#73ffffff"
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        PlayerOverlayWindow {
            id: playerTrackMenuWindow
            color: "transparent"
            flags: Qt.FramelessWindowHint | Qt.Tool
            transientParent: root
            property bool closing: false
            visible: playerPage.mainVideoVisible
                && (playerPage.trackMenuVisible || closing)

            function beginOpen() {
                if (!visible) {
                    return
                }
                closing = false
                trackMenuCloseAnimation.stop()
                trackMenuOpenAnimation.restart()
            }

            function beginClose() {
                if (!visible || closing) {
                    return
                }
                closing = true
                trackMenuOpenAnimation.stop()
                trackMenuCloseAnimation.restart()
            }

            function syncTrackMenuGeometry() {
                if (playerPage.width <= 0 || playerPage.height <= 0) {
                    return
                }
                var speedMenu = playerPage.trackMenuMode === "speed"
                var subtitleMenu = playerPage.trackMenuMode === "subtitle"
                var iptvMenu = playerPage.trackMenuMode === "iptv"
                var panelWidth = Math.min(iptvMenu ? 392 : 368,
                    Math.max(316, playerPage.width - 48))
                var rowCount = subtitleMenu
                    ? Math.max(1, mpvVideo.subtitleTracks.count + 1)
                    : iptvMenu ? Math.max(1, appViewModel.iptvPlaybackStreams.length)
                    : Math.max(1, mpvVideo.audioTracks.count)
                var panelHeight = speedMenu ? 248
                    : subtitleMenu ? Math.min(436, 192 + rowCount * 44)
                    : iptvMenu ? Math.min(440, 148 + rowCount * 66)
                    : Math.min(410, 148 + rowCount * 44)
                var margin = 20
                var minimumY = playerPage.topChromeMargin + playerPage.topChromeHeight + 12
                // Keep the entire menu above the native control window, not
                // above its button centre (which overlaps progress and buttons).
                var menuBottom = playerPage.height - playerPage.bottomChromeHeight
                    - playerPage.bottomChromeMargin - 12
                panelHeight = Math.min(panelHeight, Math.max(1, menuBottom - minimumY))
                var playerOrigin = playerPage.mapToGlobal(0, 0)
                var localX = 0
                if (playerPage.trackMenuAnchorItem) {
                    var anchorGlobal = playerPage.trackMenuAnchorItem.mapToGlobal(
                        playerPage.trackMenuAnchorItem.width / 2,
                        playerPage.trackMenuAnchorItem.height / 2)
                    playerPage.trackMenuAnchorGlobalX = anchorGlobal.x
                    playerPage.trackMenuAnchorGlobalY = anchorGlobal.y
                    localX = playerPage.trackMenuAnchorGlobalX - playerOrigin.x - panelWidth / 2
                } else if (playerPage.trackMenuAnchorGlobalX >= 0) {
                    localX = playerPage.trackMenuAnchorGlobalX - playerOrigin.x - panelWidth / 2
                } else {
                    localX = playerPage.width / 2 - panelWidth / 2
                }
                localX = Math.max(margin, Math.min(localX, playerPage.width - panelWidth - margin))
                var localY = Math.max(minimumY, menuBottom - panelHeight)
                x = Math.round(playerOrigin.x + localX)
                y = Math.round(playerOrigin.y + localY)
                width = Math.round(panelWidth)
                height = Math.round(panelHeight)
            }

            onVisibleChanged: {
                if (visible) {
                    syncTrackMenuGeometry()
                    raise()
                    playerTrackMenuRoot.forceActiveFocus()
                } else {
                    closing = false
                    trackMenuOpenAnimation.stop()
                    trackMenuCloseAnimation.stop()
                    playerTrackMenuRoot.revealProgress = 0
                }
            }

            Component.onCompleted: syncTrackMenuGeometry()

            Connections {
                target: root
                function onXChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onYChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onWidthChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onHeightChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onVisibilityChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onPlayerImmersiveChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
            }

            Connections {
                target: playerPage
                function onWidthChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onHeightChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onTopChromeHeightChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onBottomChromeHeightChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onBottomChromeMarginChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onTrackMenuModeChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onTrackMenuAnchorItemChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
            }

            Connections {
                target: mpvVideo
                function onTracksChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
            }

            Connections {
                target: appViewModel
                function onIptvPlaybackStreamsChanged() { playerTrackMenuWindow.syncTrackMenuGeometry() }
                function onPlaybackChanged() {
                    if (playerPage.trackMenuMode === "iptv" && !appViewModel.iptvPlaybackActive)
                        playerPage.closeTrackMenu(false)
                }
            }

            NumberAnimation {
                id: trackMenuOpenAnimation
                target: playerTrackMenuRoot
                property: "revealProgress"
                to: 1
                duration: 220
                easing.type: Easing.OutCubic
            }

            NumberAnimation {
                id: trackMenuCloseAnimation
                target: playerTrackMenuRoot
                property: "revealProgress"
                to: 0
                duration: 170
                easing.type: Easing.InCubic
                onStopped: {
                    if (!playerPage.trackMenuVisible) {
                        playerTrackMenuWindow.closing = false
                        Qt.callLater(function() {
                            if (!playerPage.trackMenuVisible) {
                                playerPage.trackMenuAnchorItem = null
                                playerPage.trackMenuAnchorGlobalX = -1
                                playerPage.trackMenuAnchorGlobalY = -1
                            }
                        })
                    }
                }
            }

            Item {
                id: trackMenuRevealViewport
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: Math.max(1, parent.height * playerTrackMenuRoot.revealProgress)
                clip: true

                PlayerGlassPanel {
                    id: playerTrackMenuRoot
                    width: playerTrackMenuWindow.width
                    height: playerTrackMenuWindow.height
                    anchors.bottom: parent.bottom
                    property real revealProgress: 0
                    focus: true
                    cornerRadius: 18
                    surfaceOpacity: 0.88
                    opacity: Math.min(1, revealProgress * 1.5)

                    transform: Scale {
                        origin.x: playerPage.trackMenuAnchorGlobalX >= 0
                            ? Math.max(0, Math.min(playerTrackMenuRoot.width,
                                playerPage.trackMenuAnchorGlobalX - playerTrackMenuWindow.x))
                            : playerTrackMenuRoot.width / 2
                        origin.y: playerTrackMenuRoot.height
                        xScale: 0.86 + playerTrackMenuRoot.revealProgress * 0.14
                        yScale: 0.92 + playerTrackMenuRoot.revealProgress * 0.08
                    }

                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_Escape) {
                            playerPage.closeTrackMenu()
                            event.accepted = true
                        } else {
                            playerPage.handlePlayerKey(event)
                        }
                    }

                    HoverHandler {
                        onHoveredChanged: if (hovered) playerPage.revealControls()
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Rectangle {
                                Layout.preferredWidth: 30
                                Layout.preferredHeight: 30
                                radius: 15
                                color: "#1cffffff"

                                PlayerVectorIcon {
                                    anchors.centerIn: parent
                                    width: 16
                                    height: 16
                                    kind: playerPage.trackMenuIconKind()
                                    iconColor: "#f5f5f7"
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Label {
                                    Layout.fillWidth: true
                                    text: playerPage.trackMenuTitle()
                                    color: "#ffffff"
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                MutedText {
                                    Layout.fillWidth: true
                                    text: playerPage.trackMenuHint()
                                    color: "#9effffff"
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }

                            PlayerChromeButton {
                                id: closeTrackMenuButton
                                compact: true
                                iconOnly: true
                                glassRest: true
                                iconKind: "close"
                                Accessible.name: t("action.dismiss")
                                onClicked: playerPage.closeTrackMenu()
                            }
                        }

                        // Infuse-style segmented tab switcher inside the popover
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
                            radius: 10
                            color: "#17ffffff"
                            border.width: 1
                            border.color: "#18ffffff"

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 3
                                spacing: 3

                                Repeater {
                                    model: appViewModel.iptvPlaybackActive
                                        ? [
                                            { mode: "subtitle", label: t("player.subtitles") },
                                            { mode: "audio", label: t("player.audio") },
                                            { mode: "speed", label: t("player.speed") },
                                            { mode: "iptv", label: t("iptv.playbackStreams") }
                                        ]
                                        : [
                                            { mode: "subtitle", label: t("player.subtitles") },
                                            { mode: "audio", label: t("player.audio") },
                                            { mode: "speed", label: t("player.speed") }
                                        ]

                                    delegate: Button {
                                        id: popoverTabButton
                                        required property var modelData
                                        readonly property bool selectedTab: playerPage.trackMenuMode === modelData.mode
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        padding: 0
                                        hoverEnabled: true
                                        Accessible.name: modelData.label

                                        contentItem: Label {
                                            text: popoverTabButton.modelData.label
                                            color: popoverTabButton.selectedTab ? "#111114"
                                                : popoverTabButton.hovered ? "#ffffff" : "#c4ffffff"
                                            font.pixelSize: 12
                                            font.weight: popoverTabButton.selectedTab ? Font.DemiBold : Font.Medium
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                            elide: Text.ElideRight
                                        }

                                        background: Rectangle {
                                            radius: 7
                                            color: popoverTabButton.selectedTab ? "#f2ffffff"
                                                : popoverTabButton.hovered ? "#1affffff" : "transparent"
                                            Behavior on color { ColorAnimation { duration: 120 } }
                                        }

                                        onClicked: {
                                            playerPage.trackMenuMode = modelData.mode
                                            playerPage.revealControls()
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#1affffff"
                        }

                        Button {
                            id: loadSubtitleButton
                            Layout.fillWidth: true
                            Layout.preferredHeight: 38
                            visible: playerPage.trackMenuMode === "subtitle"
                            text: t("player.loadSubtitle")
                            leftPadding: 10
                            rightPadding: 10
                            hoverEnabled: true

                            contentItem: RowLayout {
                                spacing: 9

                                Rectangle {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    radius: 11
                                    color: loadSubtitleButton.hovered ? "#30ffffff" : "#1cffffff"

                                    PlayerVectorIcon {
                                        anchors.centerIn: parent
                                        width: 13
                                        height: 13
                                        kind: "plus"
                                        iconColor: "#ffffff"
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: loadSubtitleButton.text
                                    color: "#f5f5f7"
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }

                                PlayerVectorIcon {
                                    Layout.preferredWidth: 13
                                    Layout.preferredHeight: 13
                                    kind: "chevronRight"
                                    iconColor: "#8cffffff"
                                }
                            }

                            background: Rectangle {
                                radius: 10
                                color: loadSubtitleButton.down ? "#2effffff"
                                    : loadSubtitleButton.hovered ? "#1effffff" : "#10ffffff"
                                Behavior on color { ColorAnimation { duration: 110 } }
                            }

                            onClicked: {
                                playerPage.closeTrackMenu(false)
                                appViewModel.chooseExternalSubtitle()
                            }
                        }

                        Item {
                            id: speedSliderPanel
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: playerPage.trackMenuMode === "speed"

                            readonly property real displayedSpeed: speedSlider.pressed
                                ? playerPage.sliderToSpeed(speedSlider.value)
                                : mpvVideo.speed
                            readonly property var tickMarks: [
                                { value: 0.5, pos: 0.0 },
                                { value: 1.0, pos: 0.2 },
                                { value: 1.5, pos: 0.4 },
                                { value: 2.0, pos: 0.6 },
                                { value: 3.0, pos: 0.8 },
                                { value: 5.0, pos: 1.0 }
                            ]

                            function applySpeed(nextSpeed) {
                                var clamped = Math.max(0.5, Math.min(5.0, Math.round(nextSpeed * 20) / 20))
                                mpvVideo.setSpeed(clamped)
                                playerPage.revealControls()
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.topMargin: 4
                                anchors.bottomMargin: 2
                                spacing: 12

                                // Centered hero speed value with crisp - / + fine adjustment buttons
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    Button {
                                        id: speedStepDownButton
                                        implicitWidth: 32
                                        implicitHeight: 32
                                        padding: 0
                                        hoverEnabled: true
                                        enabled: speedSliderPanel.displayedSpeed > 0.505
                                        opacity: enabled ? 1 : 0.35
                                        scale: down ? 0.92 : 1
                                        Accessible.name: "-0.05x"
                                        Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }

                                        contentItem: Item {
                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: 11
                                                height: 1.8
                                                radius: 1
                                                color: "#f5f5f7"
                                            }
                                        }

                                        background: Rectangle {
                                            radius: 16
                                            color: speedStepDownButton.down ? "#3bffffff"
                                                : speedStepDownButton.hovered ? "#24ffffff" : "#14ffffff"
                                            Behavior on color { ColorAnimation { duration: 110 } }
                                        }

                                        onClicked: speedSliderPanel.applySpeed(speedSliderPanel.displayedSpeed - 0.05)
                                    }

                                    Item {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 36

                                        Row {
                                            anchors.centerIn: parent
                                            spacing: 8

                                            Label {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: playerPage.speedLabel(speedSliderPanel.displayedSpeed)
                                                color: "#ffffff"
                                                font.pixelSize: 26
                                                font.weight: Font.DemiBold
                                            }

                                            Button {
                                                id: speedResetButton
                                                anchors.verticalCenter: parent.verticalCenter
                                                visible: Math.abs(speedSliderPanel.displayedSpeed - 1.0) >= 0.01
                                                implicitWidth: speedResetLabel.implicitWidth + 14
                                                implicitHeight: 22
                                                padding: 0
                                                hoverEnabled: true
                                                Accessible.name: "1x"

                                                contentItem: Label {
                                                    id: speedResetLabel
                                                    text: "1x"
                                                    color: speedResetButton.hovered ? "#111114" : "#e6ffffff"
                                                    font.pixelSize: 11
                                                    font.weight: Font.DemiBold
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                }

                                                background: Rectangle {
                                                    radius: 11
                                                    color: speedResetButton.hovered ? "#f2ffffff" : "#22ffffff"
                                                    Behavior on color { ColorAnimation { duration: 110 } }
                                                }

                                                onClicked: speedSliderPanel.applySpeed(1.0)
                                            }
                                        }
                                    }

                                    Button {
                                        id: speedStepUpButton
                                        implicitWidth: 32
                                        implicitHeight: 32
                                        padding: 0
                                        hoverEnabled: true
                                        enabled: speedSliderPanel.displayedSpeed < 4.995
                                        opacity: enabled ? 1 : 0.35
                                        scale: down ? 0.92 : 1
                                        Accessible.name: "+0.05x"
                                        Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }

                                        contentItem: Item {
                                            PlayerVectorIcon {
                                                anchors.centerIn: parent
                                                width: 14
                                                height: 14
                                                kind: "plus"
                                                iconColor: "#f5f5f7"
                                            }
                                        }

                                        background: Rectangle {
                                            radius: 16
                                            color: speedStepUpButton.down ? "#3bffffff"
                                                : speedStepUpButton.hovered ? "#24ffffff" : "#14ffffff"
                                            Behavior on color { ColorAnimation { duration: 110 } }
                                        }

                                        onClicked: speedSliderPanel.applySpeed(speedSliderPanel.displayedSpeed + 0.05)
                                    }
                                }

                                // Precision Apple speed slider with subtle tick marks
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    Slider {
                                        id: speedSlider
                                        Layout.fillWidth: true
                                        implicitHeight: 28
                                        from: 0.0
                                        to: 1.0
                                        stepSize: 0.005
                                        hoverEnabled: true
                                        padding: 0
                                        leftPadding: 9
                                        rightPadding: 9

                                        Binding {
                                            target: speedSlider
                                            property: "value"
                                            value: playerPage.speedToSlider(mpvVideo.speed)
                                            when: !speedSlider.pressed
                                        }

                                        onMoved: {
                                            var target = playerPage.sliderToSpeed(value)
                                            if (Math.abs(target - mpvVideo.speed) >= 0.01) {
                                                mpvVideo.setSpeed(target)
                                            }
                                            playerPage.revealControls()
                                        }

                                        onPressedChanged: {
                                            if (!pressed) {
                                                speedSliderPanel.applySpeed(playerPage.sliderToSpeed(value))
                                            }
                                        }

                                        background: Item {
                                            x: speedSlider.leftPadding
                                            y: speedSlider.topPadding + (speedSlider.availableHeight - height) / 2
                                            width: speedSlider.availableWidth
                                            height: 14

                                            Rectangle {
                                                anchors.verticalCenter: parent.verticalCenter
                                                width: parent.width
                                                height: speedSlider.hovered || speedSlider.pressed ? 6 : 5
                                                radius: height / 2
                                                color: "#2bffffff"

                                                Behavior on height { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }

                                                Rectangle {
                                                    width: speedSlider.visualPosition * parent.width
                                                    height: parent.height
                                                    radius: parent.radius
                                                    color: "#ffffff"
                                                }
                                            }

                                            Repeater {
                                                model: speedSliderPanel.tickMarks
                                                delegate: Rectangle {
                                                    required property var modelData
                                                    x: Math.round(modelData.pos * parent.width - width / 2)
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: modelData.value === 1.0 ? 2 : 1.5
                                                    height: modelData.value === 1.0 ? 12 : 9
                                                    radius: width / 2
                                                    color: modelData.value === 1.0 ? "#99ffffff" : "#42ffffff"
                                                }
                                            }
                                        }

                                        handle: Rectangle {
                                            readonly property real knobSize: 18
                                            x: speedSlider.leftPadding + speedSlider.visualPosition * speedSlider.availableWidth - knobSize / 2
                                            y: speedSlider.topPadding + (speedSlider.availableHeight - knobSize) / 2
                                            width: knobSize
                                            height: knobSize
                                            radius: knobSize / 2
                                            color: "#ffffff"
                                            scale: speedSlider.pressed ? 1.14 : speedSlider.hovered ? 1.06 : 1.0
                                            Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                                        }
                                    }

                                    // Aligned clickable scale labels beneath the slider ticks
                                    Item {
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 9
                                        Layout.rightMargin: 9
                                        Layout.preferredHeight: 20

                                        Repeater {
                                            model: speedSliderPanel.tickMarks
                                            delegate: MouseArea {
                                                id: tickLabelArea
                                                required property var modelData
                                                readonly property bool isCurrent: Math.abs(speedSliderPanel.displayedSpeed - modelData.value) < 0.03
                                                width: Math.max(28, tickLabel.implicitWidth + 6)
                                                height: 20
                                                x: Math.max(0, Math.min(parent.width - width,
                                                    modelData.pos * parent.width - width / 2))
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: speedSliderPanel.applySpeed(modelData.value)

                                                Label {
                                                    id: tickLabel
                                                    anchors.centerIn: parent
                                                    text: playerPage.speedLabel(tickLabelArea.modelData.value)
                                                    color: tickLabelArea.isCurrent || tickLabelArea.containsMouse
                                                        ? "#ffffff" : "#80ffffff"
                                                    font.pixelSize: 11
                                                    font.weight: tickLabelArea.isCurrent ? Font.DemiBold : Font.Normal
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        ListView {
                            id: iptvStreamMenu
                            objectName: "iptvStreamMenu"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: playerPage.trackMenuMode === "iptv"
                            clip: true
                            spacing: 6
                            boundsBehavior: Flickable.StopAtBounds
                            model: visible ? appViewModel.iptvPlaybackStreams : []
                            delegate: Button {
                                id: iptvStreamItem
                                required property var modelData
                                width: ListView.view.width
                                height: 60
                                hoverEnabled: true
                                leftPadding: 12
                                rightPadding: 12
                                Accessible.name: modelData.label + " " + modelData.detail
                                contentItem: RowLayout {
                                    spacing: 10
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Label {
                                            Layout.fillWidth: true
                                            text: iptvStreamItem.modelData.label
                                            color: "#ffffff"
                                            font.pixelSize: 13
                                            font.weight: iptvStreamItem.modelData.current ? Font.DemiBold : Font.Medium
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: iptvStreamItem.modelData.detail
                                            color: iptvStreamItem.modelData.failed ? "#ff9f9a" : "#9effffff"
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }
                                    }
                                    PlayerVectorIcon {
                                        visible: iptvStreamItem.modelData.current
                                        Layout.preferredWidth: 16
                                        Layout.preferredHeight: 16
                                        kind: "check"
                                        iconColor: theme.mediaAccent
                                    }
                                }
                                background: Rectangle {
                                    radius: 10
                                    color: iptvStreamItem.modelData.current ? "#26ffffff"
                                        : iptvStreamItem.down ? "#2effffff"
                                        : iptvStreamItem.hovered ? "#1cffffff" : "#0effffff"
                                    border.width: iptvStreamItem.activeFocus ? 2 : 0
                                    border.color: "#b3ffffff"
                                    Behavior on color { ColorAnimation { duration: 110 } }
                                }
                                onClicked: {
                                    playerPage.selectIptvStream(modelData.id)
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: playerPage.trackMenuMode !== "speed" && playerPage.trackMenuMode !== "iptv"

                            ListView {
                                id: trackMenuList
                                anchors.fill: parent
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                spacing: 4
                                cacheBuffer: 400
                                reuseItems: true
                                pixelAligned: true
                                model: playerPage.trackMenuMode === "subtitle"
                                    ? mpvVideo.subtitleTracks
                                    : mpvVideo.audioTracks

                                header: Button {
                                    id: subtitleOffItem
                                    width: trackMenuList.width
                                    height: playerPage.trackMenuMode === "subtitle" ? 40 : 0
                                    visible: playerPage.trackMenuMode === "subtitle"
                                    leftPadding: 12
                                    rightPadding: 12
                                    hoverEnabled: true

                                    contentItem: RowLayout {
                                        spacing: 10

                                        Label {
                                            Layout.fillWidth: true
                                            text: t("player.subtitleOff")
                                            color: "#ebffffff"
                                            font.pixelSize: 13
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                            verticalAlignment: Text.AlignVCenter
                                        }

                                        Rectangle {
                                            Layout.preferredWidth: 36
                                            Layout.preferredHeight: 20
                                            radius: 6
                                            color: "#18ffffff"

                                            Label {
                                                anchors.centerIn: parent
                                                text: "OFF"
                                                color: "#a8ffffff"
                                                font.pixelSize: 10
                                                font.weight: Font.DemiBold
                                            }
                                        }
                                    }

                                    background: Rectangle {
                                        radius: 10
                                        color: subtitleOffItem.down ? "#2effffff"
                                            : subtitleOffItem.hovered ? "#1cffffff" : "transparent"
                                        Behavior on color { ColorAnimation { duration: 110 } }
                                    }

                                    onClicked: {
                                        mpvVideo.selectSubtitleTrack(-1)
                                        playerPage.closeTrackMenu()
                                    }
                                }

                                delegate: Button {
                                    id: trackMenuItem
                                    width: ListView.view.width
                                    height: 40
                                    leftPadding: 12
                                    rightPadding: 12
                                    hoverEnabled: true
                                    scale: down ? 0.985 : 1
                                    property int trackIndex: index
                                    property bool selectedTrack: model.selected
                                    property string trackTitle: model.displayName ? model.displayName : "--"

                                    Behavior on scale {
                                        NumberAnimation { duration: 80; easing.type: Easing.OutCubic }
                                    }

                                    contentItem: RowLayout {
                                        spacing: 8

                                        Label {
                                            Layout.fillWidth: true
                                            text: trackMenuItem.trackTitle
                                            color: trackMenuItem.selectedTrack ? "#ffffff" : "#e0ffffff"
                                            font.pixelSize: 13
                                            font.weight: trackMenuItem.selectedTrack ? Font.DemiBold : Font.Normal
                                            elide: Text.ElideRight
                                            verticalAlignment: Text.AlignVCenter
                                        }

                                        Rectangle {
                                            visible: model.codec && model.codec.length > 0
                                            implicitWidth: trackCodecLabel.implicitWidth + 12
                                            implicitHeight: 20
                                            radius: 6
                                            color: trackMenuItem.selectedTrack ? "#28ffffff" : "#16ffffff"

                                            Label {
                                                id: trackCodecLabel
                                                anchors.centerIn: parent
                                                text: model.codec ? model.codec.toUpperCase() : ""
                                                color: trackMenuItem.selectedTrack ? "#ffffff" : "#a8ffffff"
                                                font.pixelSize: 10
                                                font.weight: Font.DemiBold
                                            }
                                        }

                                        Item {
                                            Layout.preferredWidth: 16
                                            Layout.preferredHeight: 16

                                            PlayerVectorIcon {
                                                anchors.fill: parent
                                                visible: trackMenuItem.selectedTrack
                                                kind: "check"
                                                iconColor: theme.mediaAccent
                                            }
                                        }
                                    }

                                    background: Rectangle {
                                        radius: 10
                                        color: trackMenuItem.selectedTrack
                                            ? (trackMenuItem.down ? "#36ffffff" : "#24ffffff")
                                            : trackMenuItem.down ? "#2effffff"
                                            : trackMenuItem.hovered ? "#1affffff" : "transparent"
                                        border.width: trackMenuItem.activeFocus ? 2 : 0
                                        border.color: "#b3ffffff"
                                        Behavior on color { ColorAnimation { duration: 110 } }
                                    }

                                    onClicked: {
                                        if (playerPage.trackMenuMode === "subtitle") {
                                            mpvVideo.selectSubtitleTrack(trackIndex)
                                        } else {
                                            mpvVideo.selectAudioTrack(trackIndex)
                                        }
                                        playerPage.closeTrackMenu()
                                    }
                                }
                            }

                            MutedText {
                                anchors.centerIn: parent
                                visible: playerPage.trackMenuMode === "audio" && mpvVideo.audioTracks.count === 0
                                text: t("player.noAudioTracks")
                                color: "#9effffff"
                            }
                        }
                    }
                }
            }
        }

        PlayerOverlayWindow {
            id: playerIptvChannelWindow
            color: "transparent"
            flags: Qt.FramelessWindowHint | Qt.Tool
            transientParent: root
            visible: playerPage.mainVideoVisible
                && playerPage.iptvChannelListVisible
                && appViewModel.iptvPlaybackActive

            function syncChannelListGeometry() {
                if (playerPage.width <= 0 || playerPage.height <= 0) {
                    return
                }
                var margin = 20
                var maxWidth = Math.max(220, playerPage.width - margin * 2)
                var panelWidth = Math.min(maxWidth, Math.min(430, Math.max(320, playerPage.width * 0.36)))
                var availableHeight = playerPage.height - playerPage.topChromeMargin - playerPage.topChromeHeight
                    - playerPage.bottomChromeHeight - playerPage.bottomChromeMargin - margin * 2
                if (availableHeight < 220) {
                    availableHeight = Math.max(160, playerPage.height - margin * 2)
                }
                var panelHeight = Math.min(620, availableHeight)
                var playerOrigin = playerPage.mapToGlobal(0, 0)
                var localX = Math.max(margin, playerPage.width - panelWidth - margin)
                var preferredY = playerPage.topChromeMargin + playerPage.topChromeHeight + margin
                var maxY = playerPage.height - playerPage.bottomChromeHeight
                    - playerPage.bottomChromeMargin - panelHeight - margin
                var localY = Math.max(margin, Math.min(preferredY, maxY))
                x = Math.round(playerOrigin.x + localX)
                y = Math.round(playerOrigin.y + localY)
                width = Math.round(panelWidth)
                height = Math.round(panelHeight)
            }

            onVisibleChanged: {
                syncChannelListGeometry()
                if (visible) {
                    raise()
                    playerIptvChannelRoot.forceActiveFocus()
                    Qt.callLater(playerPage.positionCurrentIptvChannel)
                }
            }

            Component.onCompleted: syncChannelListGeometry()

            Connections {
                target: root
                function onXChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onYChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onWidthChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onHeightChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onVisibilityChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onPlayerImmersiveChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
            }

            Connections {
                target: playerPage
                function onWidthChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onHeightChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onTopChromeHeightChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
                function onBottomChromeHeightChanged() { playerIptvChannelWindow.syncChannelListGeometry() }
            }

            Connections {
                target: appViewModel
                function onPlaybackChanged() {
                    if (!appViewModel.iptvPlaybackActive) {
                        playerPage.iptvChannelListVisible = false
                        return
                    }
                    if (playerIptvChannelWindow.visible) {
                        Qt.callLater(playerPage.positionCurrentIptvChannel)
                    }
                }
                function onIptvSearchTextChanged() { Qt.callLater(playerPage.positionCurrentIptvChannel) }
                function onIptvSelectedGroupChanged() { Qt.callLater(playerPage.positionCurrentIptvChannel) }
            }

            PlayerGlassPanel {
                id: playerIptvChannelRoot
                anchors.fill: parent
                focus: true
                cornerRadius: 18
                surfaceOpacity: 0.88

                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_Escape) {
                        playerPage.closeIptvChannelList()
                        event.accepted = true
                    } else {
                        playerPage.handlePlayerKey(event)
                    }
                }

                HoverHandler {
                    onHoveredChanged: if (hovered) playerPage.revealControls()
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                Layout.fillWidth: true
                                text: t("iptv.playerChannels")
                                color: "#ffffff"
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: appViewModel.iptvChannels.count + " " + t("iptv.channels")
                                color: "#9effffff"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }

                        PlayerChromeButton {
                            id: closeIptvChannelsButton
                            compact: true
                            iconOnly: true
                            glassRest: true
                            iconKind: "close"
                            Accessible.name: t("action.dismiss")
                            onClicked: playerPage.closeIptvChannelList()
                        }
                    }

                    ModernTextField {
                        Layout.fillWidth: true
                        placeholderText: t("iptv.search")
                        text: appViewModel.iptvSearchText
                        onTextChanged: appViewModel.iptvSearchText = text
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: appViewModel.iptvGroups.length > 0 ? 38 : 0
                        visible: appViewModel.iptvGroups.length > 0
                        clip: true
                        orientation: ListView.Horizontal
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 8
                        model: appViewModel.iptvGroups
                        cacheBuffer: 500
                        reuseItems: true
                        pixelAligned: true

                        delegate: SeasonPill {
                            width: Math.min(160, Math.max(76, modelData.length * 8 + 32))
                            height: 34
                            title: modelData === "All" ? t("iptv.allGroups") : modelData
                            selected: modelData === appViewModel.iptvSelectedGroup
                            onActivated: appViewModel.selectIptvGroup(modelData)
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: "#33545454"
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ListView {
                            id: playerIptvChannelList
                            anchors.fill: parent
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            spacing: 6
                            model: appViewModel.iptvChannels
                            cacheBuffer: 400
                            reuseItems: true
                            pixelAligned: true

                            delegate: Button {
                                id: iptvChannelItem
                                width: playerIptvChannelList.width
                                height: 58
                                leftPadding: 10
                                rightPadding: 10
                                property bool selectedChannel: model.channelId === appViewModel.currentIptvChannelId
                                property bool hasLogo: model.logoUrl && model.logoUrl.length > 0

                                contentItem: RowLayout {
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredWidth: 38
                                        Layout.preferredHeight: 38
                                        radius: 19
                                        color: iptvChannelItem.selectedChannel ? "#363636" : "#222222"
                                        border.color: iptvChannelItem.selectedChannel ? "#8cffffff" : "#464646"
                                        clip: true

                                        Image {
                                            id: playerChannelLogoImage
                                            anchors.fill: parent
                                            anchors.margins: 5
                                            source: iptvChannelItem.hasLogo ? model.logoUrl : ""
                                            fillMode: Image.PreserveAspectFit
                                            asynchronous: true
                                            visible: iptvChannelItem.hasLogo
                                        }

                                        ThumbnailLoadingIcon {
                                            anchors.centerIn: parent
                                            iconSize: 18
                                            running: iptvChannelItem.hasLogo && playerChannelLogoImage.status === Image.Loading
                                            accentColor: "#ffffff"
                                        }

                                        Label {
                                            anchors.centerIn: parent
                                            visible: !iptvChannelItem.hasLogo
                                            text: model.name && model.name.length > 0 ? model.name.charAt(0).toUpperCase() : "I"
                                            color: "#ffffff"
                                            font.pixelSize: 15
                                            font.bold: true
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        Label {
                                            Layout.fillWidth: true
                                            text: model.name
                                            color: "#ffffff"
                                            font.pixelSize: 14
                                            font.bold: iptvChannelItem.selectedChannel
                                            elide: Text.ElideRight
                                            verticalAlignment: Text.AlignVCenter
                                        }

                                        MutedText {
                                            Layout.fillWidth: true
                                            text: (model.groupName && model.groupName.length > 0 ? model.groupName : t("iptv.allGroups"))
                                                + ((model.resolution && model.resolution.length > 0)
                                                    ? " · " + model.resolution : "")
                                                + (model.streamCount > 1
                                                    ? " · " + t("iptv.streamCount").arg(model.streamCount) : "")
                                            color: "#a2a2a2"
                                            elide: Text.ElideRight
                                        }
                                    }

                                    Row {
                                        visible: iptvChannelItem.selectedChannel
                                        spacing: 5
                                        Rectangle {
                                            width: 6
                                            height: 6
                                            radius: 3
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: "#ff453a"
                                        }
                                        Label {
                                            text: t("iptv.nowPlaying")
                                            color: "#ffffff"
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                }

                                background: Rectangle {
                                    radius: 11
                                    color: iptvChannelItem.down ? "#33ffffff"
                                        : iptvChannelItem.selectedChannel ? "#26ffffff"
                                        : iptvChannelItem.hovered ? "#1affffff"
                                        : "#0cffffff"
                                    border.width: iptvChannelItem.selectedChannel ? 1 : 0
                                    border.color: "#33ffffff"
                                    Behavior on color { ColorAnimation { duration: 110 } }
                                }

                                onClicked: {
                                    if (!selectedChannel) {
                                        appViewModel.playIptvChannel(index)
                                    }
                                    playerPage.revealControls()
                                    Qt.callLater(playerPage.raiseChromeWindows)
                                    Qt.callLater(playerPage.positionCurrentIptvChannel)
                                }
                            }
                        }

                        MutedText {
                            anchors.centerIn: parent
                            visible: appViewModel.iptvChannels.count === 0
                            text: t("iptv.noChannels")
                            color: "#b7b7b7"
                        }
                    }
                }
            }
        }

        PlayerOverlayWindow {
            id: playerTopChromeWindow
            color: "transparent"
            flags: Qt.FramelessWindowHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
            transientParent: root
            visible: playerPage.chromeWindowActive

            function syncChromeGeometry() {
                if (playerPage.width <= 0 || playerPage.height <= 0) {
                    return
                }
                var origin = playerPage.mapToGlobal(0, 0)
                if (playerPage.traditionalLayout) {
                    var panelWidth = Math.min(Math.max(360, playerPage.width - 36), 600)
                    var panelHeight = playerPage.traditionalChromeHeight
                    var panelX = Math.max(18, (playerPage.width - panelWidth) / 2)
                    var panelY = Math.max(18, playerPage.height - panelHeight - playerPage.bottomChromeMargin)
                    x = Math.round(origin.x + panelX)
                    y = Math.round(origin.y + panelY)
                    width = Math.round(Math.min(panelWidth, playerPage.width - panelX * 2))
                    height = Math.round(panelHeight + playerPage.bottomChromeSlidePad)
                    return
                }
                var edgeInset = 20
                var topWidth = Math.max(1, playerPage.width - edgeInset * 2)
                var topPad = Math.min(playerPage.topChromeMargin, playerPage.topChromeSlidePad)
                x = Math.round(origin.x + edgeInset)
                y = Math.round(origin.y + playerPage.topChromeMargin - topPad)
                width = Math.round(topWidth)
                height = playerPage.topChromeHeight + topPad
            }

            onVisibleChanged: {
                if (visible) {
                    syncChromeGeometry()
                    if (playerLoadingWindow.visible) {
                        playerLoadingWindow.syncLoadingGeometry()
                        playerLoadingWindow.raise()
                    }
                    raise()
                }
            }

            Component.onCompleted: syncChromeGeometry()

            Connections {
                target: root
                function onXChanged() { playerTopChromeWindow.syncChromeGeometry() }
                function onYChanged() { playerTopChromeWindow.syncChromeGeometry() }
                function onWidthChanged() { playerTopChromeWindow.syncChromeGeometry() }
                function onHeightChanged() { playerTopChromeWindow.syncChromeGeometry() }
                function onVisibilityChanged() { playerTopChromeWindow.syncChromeGeometry() }
                function onPlayerImmersiveChanged() { playerTopChromeWindow.syncChromeGeometry() }
            }

            Connections {
                target: playerPage
                function onWidthChanged() { playerTopChromeWindow.syncChromeGeometry() }
                function onHeightChanged() { playerTopChromeWindow.syncChromeGeometry() }
                function onTraditionalLayoutChanged() { playerTopChromeWindow.syncChromeGeometry() }
            }

            Item {
                id: playerTopChromeRoot
                anchors.fill: parent
                focus: true

                Keys.onPressed: function(event) {
                    playerPage.handlePlayerKey(event)
                }

                // Infuse / Apple TV floating top HUD (split left & right capsules)
                Item {
                    id: playerTopControls
                    readonly property real topPad: Math.min(playerPage.topChromeMargin, playerPage.topChromeSlidePad)
                    x: 0
                    y: topPad - (1.0 - playerPage.controlsReveal) * 10
                    width: parent.width
                    height: playerPage.topChromeHeight
                    visible: !playerPage.traditionalLayout
                    enabled: playerPage.controlsShouldBeVisible
                    opacity: Math.min(1.0, playerPage.controlsReveal * 1.15)
                    readonly property string eyebrow: playerPage.mediaEyebrowText()
                    readonly property real macLeftPad: root.macTrafficLightsInset > 0
                        ? Math.max(0, root.macTrafficLightsInset - 20) : 0

                    transform: Scale {
                        origin.x: playerTopControls.width / 2
                        origin.y: 0
                        xScale: 0.985 + 0.015 * playerPage.controlsReveal
                        yScale: 0.985 + 0.015 * playerPage.controlsReveal
                    }

                    DragHandler {
                        target: null
                        acceptedButtons: Qt.LeftButton
                        enabled: root.usesCustomTitleBar && root.visibility !== Window.FullScreen
                        onActiveChanged: {
                            if (active && root.visibility !== Window.FullScreen) {
                                windowAppearanceController.startSystemMove()
                            }
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: playerTopControls.macLeftPad
                        spacing: 12

                        // Left: circular frosted Back button + floating title / exit confirmation capsule
                        RowLayout {
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 10

                            PlayerGlassPanel {
                                Layout.preferredWidth: 38
                                Layout.preferredHeight: 38
                                cornerRadius: 19
                                surfaceOpacity: 0.78

                                HoverHandler {
                                    id: topBackHover
                                    onPointChanged: playerPage.revealControls()
                                }

                                Button {
                                    id: topBackButton
                                    anchors.fill: parent
                                    padding: 0
                                    hoverEnabled: true
                                    scale: down ? 0.92 : 1
                                    Accessible.name: t("action.exitPlayback")

                                    Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }

                                    contentItem: Item {
                                        PlayerVectorIcon {
                                            anchors.centerIn: parent
                                            width: 18
                                            height: 18
                                            kind: "back"
                                            iconColor: "#f5f5f7"
                                        }
                                    }

                                    background: Rectangle {
                                        radius: 19
                                        color: topBackButton.down ? "#3dffffff"
                                            : topBackButton.hovered ? "#22ffffff" : "transparent"
                                        Behavior on color { ColorAnimation { duration: 110 } }
                                    }

                                    onClicked: playerPage.exitPlaybackImmediately()
                                }
                            }

                            PlayerGlassPanel {
                                id: topTitleCapsule
                                readonly property bool twoLine: !playerPage.exitConfirmVisible
                                    && playerTopControls.eyebrow.length > 0
                                Layout.preferredHeight: twoLine ? 44 : 38
                                Layout.preferredWidth: Math.min(
                                    Math.max(180, playerTopControls.width * 0.52),
                                    topTitleRow.implicitWidth + 28)
                                cornerRadius: twoLine ? 16 : 19
                                surfaceOpacity: 0.78

                                HoverHandler {
                                    id: topTitleHover
                                    onPointChanged: playerPage.revealControls()
                                }

                                RowLayout {
                                    id: topTitleRow
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 14
                                    spacing: 10

                                    Rectangle {
                                        visible: !playerPage.exitConfirmVisible && appViewModel.iptvPlaybackActive
                                        Layout.preferredWidth: 7
                                        Layout.preferredHeight: 7
                                        radius: 3.5
                                        color: "#ff453a"
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1

                                        Label {
                                            visible: topTitleCapsule.twoLine
                                            Layout.fillWidth: true
                                            text: playerTopControls.eyebrow
                                            color: "#b0ffffff"
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: playerPage.exitConfirmVisible
                                                ? t("dialog.exitPlaybackPrompt")
                                                : appViewModel.selectedItemName
                                            color: "#f5f5f7"
                                            font.pixelSize: topTitleCapsule.twoLine ? 13 : 14
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                    }

                                    PlayerChromeButton {
                                        visible: playerPage.exitConfirmVisible
                                        compact: false
                                        text: t("action.cancel")
                                        implicitHeight: 28
                                        Accessible.name: text
                                        onClicked: playerPage.cancelExitPlayback()
                                    }

                                    PlayerChromeButton {
                                        visible: playerPage.exitConfirmVisible
                                        compact: false
                                        danger: true
                                        text: t("action.exitPlayback")
                                        implicitHeight: 28
                                        Accessible.name: text
                                        onClicked: playerPage.confirmExitPlayback()
                                    }
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        // Right: fixed-width right-aligned airport split-flap live metrics capsule
                        PlayerGlassPanel {
                            visible: !playerPage.exitConfirmVisible
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredHeight: 36
                            Layout.preferredWidth: 204
                            cornerRadius: 18
                            surfaceOpacity: 0.78

                            HoverHandler {
                                id: topMetricsHover
                                onPointChanged: playerPage.revealControls()
                            }

                            Button {
                                id: topMetricsChip
                                anchors.fill: parent
                                padding: 0
                                hoverEnabled: true
                                Accessible.name: t("player.videoInfo")
                                readonly property var netParts: playerPage.networkSpeedParts(mpvVideo.networkSpeedBytesPerSecond)

                                contentItem: Item {
                                    anchors.fill: parent

                                    Row {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 6

                                        // FPS split-flap readout (right-aligned)
                                        Row {
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 4

                                            SplitFlapText {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: playerPage.liveFrameRateDigits(mpvVideo.currentFrameRate)
                                                slotCount: 4
                                                cellWidth: 11
                                                cellHeight: 20
                                                fontSize: 11
                                                animationsEnabled: appViewModel.pageTransitionsEnabled
                                            }

                                            Label {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: "FPS"
                                                color: "#99ffffff"
                                                font.pixelSize: 10
                                                font.weight: Font.DemiBold
                                            }
                                        }

                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: "\u00B7"
                                            color: "#66ffffff"
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                        }

                                        // Network speed split-flap readout (fixed right-aligned slot)
                                        Item {
                                            width: 84
                                            height: 20
                                            anchors.verticalCenter: parent.verticalCenter

                                            Row {
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                spacing: 3

                                                SplitFlapText {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: topMetricsChip.netParts.value
                                                    slotCount: 4
                                                    cellWidth: 11
                                                    cellHeight: 20
                                                    fontSize: 11
                                                    animationsEnabled: appViewModel.pageTransitionsEnabled
                                                }

                                                SplitFlapText {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    visible: topMetricsChip.netParts.unit.length > 0
                                                    text: topMetricsChip.netParts.unit
                                                    singleFlap: true
                                                    cellWidth: 32
                                                    cellHeight: 20
                                                    fontSize: 10
                                                    textColor: "#b8ffffff"
                                                    animationsEnabled: appViewModel.pageTransitionsEnabled
                                                }
                                            }
                                        }
                                    }
                                }

                                background: Rectangle {
                                    radius: 18
                                    color: playerPage.videoInfoVisible && playerPage.infoFromTop ? "#26ffffff"
                                        : topMetricsChip.down ? "#33ffffff"
                                        : topMetricsChip.hovered ? "#1affffff" : "transparent"
                                    Behavior on color { ColorAnimation { duration: 110 } }
                                }

                                onClicked: playerPage.openVideoInfo(topMetricsChip, true)
                            }
                        }
                    }
                }

                // Traditional compact single-bar HUD (upgraded to glass material + vector icons)
                PlayerGlassPanel {
                    id: traditionalPlayerControls
                    visible: playerPage.traditionalLayout
                    enabled: playerPage.controlsShouldBeVisible
                    x: 0
                    y: (1.0 - playerPage.controlsReveal) * playerPage.bottomChromeSlidePad
                    width: parent.width
                    height: playerPage.traditionalChromeHeight
                    cornerRadius: 18
                    surfaceOpacity: 0.85
                    opacity: playerPage.controlsReveal

                    transform: Scale {
                        origin.x: traditionalPlayerControls.width / 2
                        origin.y: traditionalPlayerControls.height
                        xScale: 0.97 + 0.03 * playerPage.controlsReveal
                        yScale: 0.97 + 0.03 * playerPage.controlsReveal
                    }

                    HoverHandler {
                        id: traditionalChromeHover
                        onPointChanged: playerPage.revealControls()
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.topMargin: 8
                        anchors.bottomMargin: 8
                        spacing: 5

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            PlayerChromeButton {
                                id: traditionalExitButton
                                compact: true
                                iconOnly: true
                                iconKind: "back"
                                danger: hovered
                                Accessible.name: t("action.exitPlayback")
                                onClicked: playerPage.exitPlaybackImmediately()
                            }

                            Label {
                                Layout.fillWidth: true
                                text: playerPage.exitConfirmVisible
                                    ? t("dialog.exitPlaybackPrompt") : appViewModel.selectedItemName
                                color: "#f5f5f7"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                elide: Text.ElideMiddle
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }

                            MutedText {
                                visible: !playerPage.exitConfirmVisible
                                Layout.preferredWidth: 132
                                text: playerPage.playbackMetricsText()
                                color: "#b8ffffff"
                                font.pixelSize: 10
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }

                            PlayerChromeButton {
                                objectName: "traditionalMiniPlayerButton"
                                visible: !playerPage.exitConfirmVisible && mpvVideo.pictureInPictureSupported
                                compact: true
                                iconOnly: true
                                iconKind: "pip"
                                Accessible.name: t("action.pictureInPicture")
                                onClicked: playerPage.openMiniPlayer()
                            }

                            PlayerChromeButton {
                                id: traditionalFullscreenButton
                                compact: true
                                iconOnly: true
                                visible: !playerPage.exitConfirmVisible
                                iconKind: playerPage.immersive ? "exitFullscreen" : "fullscreen"
                                Accessible.name: playerPage.immersive ? t("action.exitFullscreen") : t("action.fullscreen")
                                onClicked: playerPage.toggleFullscreen()
                            }

                            PlayerChromeButton {
                                id: traditionalCancelExitButton
                                compact: true
                                iconOnly: true
                                visible: playerPage.exitConfirmVisible
                                iconKind: "close"
                                Accessible.name: t("action.cancel")
                                onClicked: playerPage.cancelExitPlayback()
                            }

                            PlayerChromeButton {
                                id: traditionalConfirmExitButton
                                compact: true
                                iconOnly: true
                                visible: playerPage.exitConfirmVisible
                                iconKind: "check"
                                danger: true
                                Accessible.name: t("action.exitPlayback")
                                onClicked: playerPage.confirmExitPlayback()
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40

                            RowLayout {
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4

                                PlayerChromeButton {
                                    compact: true
                                    iconOnly: true
                                    iconKind: playerPage.volumeIconKind()
                                    Accessible.name: t("player.volume")
                                    onClicked: playerPage.toggleMute()
                                }

                                ModernSlider {
                                    id: traditionalVolumeSlider
                                    onMedia: true
                                    compactHandle: true
                                    fillColor: "#ffffff"
                                    Layout.preferredWidth: 68
                                    from: 0
                                    to: 100
                                    value: mpvVideo.volume
                                    onMoved: mpvVideo.setVolume(value)
                                }
                            }

                            Row {
                                anchors.centerIn: parent
                                spacing: 6

                                PlayerTransportButton {
                                    id: traditionalRewindButton
                                    anchors.verticalCenter: parent.verticalCenter
                                    implicitWidth: 34
                                    implicitHeight: 34
                                    iconKind: "rewind15"
                                    Accessible.name: t("action.rewind15")
                                    onClicked: {
                                        mpvVideo.seekRelative(-15)
                                        playerPage.beginSeekLoading()
                                        appViewModel.reportPlaybackProgress(Math.max(0, mpvVideo.position - 15), mpvVideo.duration, mpvVideo.paused)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerTransportButton {
                                    id: traditionalPauseButton
                                    anchors.verticalCenter: parent.verticalCenter
                                    implicitWidth: 38
                                    implicitHeight: 38
                                    primaryAction: true
                                    iconKind: mpvVideo.paused ? "play" : "pause"
                                    Accessible.name: mpvVideo.paused ? t("action.resume") : t("action.pause")
                                    onClicked: {
                                        mpvVideo.togglePause()
                                        appViewModel.reportPlaybackProgress(mpvVideo.position, mpvVideo.duration, mpvVideo.paused)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerTransportButton {
                                    id: traditionalForwardButton
                                    anchors.verticalCenter: parent.verticalCenter
                                    implicitWidth: 34
                                    implicitHeight: 34
                                    iconKind: "forward15"
                                    Accessible.name: t("action.forward15")
                                    onClicked: {
                                        mpvVideo.seekRelative(15)
                                        playerPage.beginSeekLoading()
                                        appViewModel.reportPlaybackProgress(mpvVideo.position + 15, mpvVideo.duration, mpvVideo.paused)
                                        playerPage.revealControls()
                                    }
                                }
                            }

                            RowLayout {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 3

                                PlayerChromeButton {
                                    id: traditionalIptvStreamButton
                                    objectName: "traditionalIptvStreamButton"
                                    compact: true
                                    iconOnly: true
                                    visible: appViewModel.iptvPlaybackActive
                                    iconKind: "streamQuality"
                                    active: playerPage.trackMenuVisible && playerPage.trackMenuMode === "iptv"
                                    enabled: appViewModel.iptvPlaybackStreams.length > 0
                                    Accessible.name: t("iptv.playbackStreams")
                                    onClicked: {
                                        playerPage.openTrackMenu("iptv", traditionalIptvStreamButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: traditionalSubtitleButton
                                    compact: true
                                    iconOnly: true
                                    iconKind: "subtitles"
                                    active: playerPage.trackMenuVisible && playerPage.trackMenuMode === "subtitle"
                                    Accessible.name: t("player.subtitles")
                                    onClicked: {
                                        playerPage.openTrackMenu("subtitle", traditionalSubtitleButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: traditionalAudioButton
                                    compact: true
                                    iconOnly: true
                                    iconKind: "audioTrack"
                                    active: playerPage.trackMenuVisible && playerPage.trackMenuMode === "audio"
                                    enabled: mpvVideo.audioTracks.count > 0
                                    Accessible.name: t("player.audio")
                                    onClicked: {
                                        playerPage.openTrackMenu("audio", traditionalAudioButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: traditionalSpeedButton
                                    readonly property bool customSpeed: Math.abs(mpvVideo.speed - 1.0) >= 0.01
                                    compact: !customSpeed
                                    iconOnly: !customSpeed
                                    flatRest: true
                                    implicitWidth: customSpeed ? 44 : 32
                                    implicitHeight: 30
                                    leftPadding: customSpeed ? 6 : 0
                                    rightPadding: customSpeed ? 6 : 0
                                    iconKind: customSpeed ? "" : "speed"
                                    text: customSpeed ? playerPage.speedLabel(mpvVideo.speed) : ""
                                    active: (playerPage.trackMenuVisible && playerPage.trackMenuMode === "speed") || customSpeed
                                    Accessible.name: t("player.currentSpeed") + " " + playerPage.speedLabel(mpvVideo.speed)
                                    onClicked: {
                                        playerPage.openTrackMenu("speed", traditionalSpeedButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: traditionalInfoButton
                                    compact: true
                                    iconOnly: true
                                    iconKind: "info"
                                    active: playerPage.videoInfoVisible
                                    Accessible.name: t("player.info")
                                    onClicked: playerPage.openVideoInfo(traditionalInfoButton, false)
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            MutedText {
                                text: playerPage.formatTime(playerPage.displayedPlaybackPosition)
                                color: "#e0ffffff"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }

                            ModernSlider {
                                id: traditionalProgressSlider
                                onMedia: true
                                fillColor: "#ffffff"
                                Layout.fillWidth: true
                                implicitHeight: 16
                                from: 0
                                to: Math.max(1, mpvVideo.duration)
                                value: playerPage.displayedPlaybackPosition
                                onPressedChanged: {
                                    if (pressed) {
                                        playerPage.beginProgressSeek(value)
                                    } else {
                                        playerPage.commitProgressSeek()
                                    }
                                }
                                onMoved: playerPage.updateProgressSeek(value)
                            }

                            MutedText {
                                text: "-" + playerPage.formatTime(Math.max(0, mpvVideo.duration - playerPage.displayedPlaybackPosition))
                                color: "#e0ffffff"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                        }
                    }
                }
            }
        }

        // Infuse / Apple TV floating bottom frosted glass control capsule
        PlayerOverlayWindow {
            id: playerBottomChromeWindow
            color: "transparent"
            flags: Qt.FramelessWindowHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
            transientParent: root
            visible: playerPage.chromeWindowActive && !playerPage.traditionalLayout

            function syncChromeGeometry() {
                if (playerPage.width <= 0 || playerPage.height <= 0) {
                    return
                }
                var panelWidth = Math.min(920, Math.max(580, playerPage.width - 48))
                panelWidth = Math.min(panelWidth, Math.max(1, playerPage.width - 24))
                var panelX = Math.max(12, (playerPage.width - panelWidth) / 2)
                var panelY = playerPage.height - playerPage.bottomChromeHeight - playerPage.bottomChromeMargin
                var origin = playerPage.mapToGlobal(panelX, panelY)
                x = Math.round(origin.x)
                y = Math.round(origin.y)
                width = Math.round(panelWidth)
                height = playerPage.bottomChromeHeight + playerPage.bottomChromeSlidePad
            }

            onVisibleChanged: {
                if (visible) {
                    syncChromeGeometry()
                    if (playerLoadingWindow.visible) {
                        playerLoadingWindow.syncLoadingGeometry()
                        playerLoadingWindow.raise()
                    }
                    raise()
                }
            }
            Component.onCompleted: syncChromeGeometry()

            Connections {
                target: root
                function onXChanged() { playerBottomChromeWindow.syncChromeGeometry() }
                function onYChanged() { playerBottomChromeWindow.syncChromeGeometry() }
                function onWidthChanged() { playerBottomChromeWindow.syncChromeGeometry() }
                function onHeightChanged() { playerBottomChromeWindow.syncChromeGeometry() }
                function onVisibilityChanged() { playerBottomChromeWindow.syncChromeGeometry() }
                function onPlayerImmersiveChanged() { playerBottomChromeWindow.syncChromeGeometry() }
            }

            Connections {
                target: playerPage
                function onWidthChanged() { playerBottomChromeWindow.syncChromeGeometry() }
                function onHeightChanged() { playerBottomChromeWindow.syncChromeGeometry() }
            }

            Item {
                id: playerBottomChromeRoot
                anchors.fill: parent
                focus: true

                Keys.onPressed: function(event) {
                    playerPage.handlePlayerKey(event)
                }

                PlayerGlassPanel {
                    id: playerBottomControls
                    x: 0
                    y: (1.0 - playerPage.controlsReveal) * playerPage.bottomChromeSlidePad
                    width: parent.width
                    height: playerPage.bottomChromeHeight
                    enabled: playerPage.controlsShouldBeVisible
                    cornerRadius: 22
                    surfaceOpacity: 0.78
                    opacity: playerPage.controlsReveal

                    transform: Scale {
                        origin.x: playerBottomControls.width / 2
                        origin.y: playerBottomControls.height
                        xScale: 0.97 + 0.03 * playerPage.controlsReveal
                        yScale: 0.97 + 0.03 * playerPage.controlsReveal
                    }

                    HoverHandler {
                        id: bottomChromeHover
                        onPointChanged: playerPage.revealControls()
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 20
                        anchors.rightMargin: 20
                        anchors.topMargin: 12
                        anchors.bottomMargin: 12
                        spacing: 8

                        // Row 1: Precision Apple media scrubber with elapsed & clickable remaining/total time
                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34

                            RowLayout {
                                id: scrubberRow
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 24
                                spacing: 12

                                Label {
                                    Layout.preferredWidth: mpvVideo.duration >= 3600 ? 54 : 42
                                    text: playerPage.formatTime(playerPage.displayedPlaybackPosition)
                                    color: "#ebffffff"
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    horizontalAlignment: Text.AlignRight
                                    verticalAlignment: Text.AlignVCenter
                                }

                                Item {
                                    id: progressTrackContainer
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 24

                                    readonly property bool seekable: mpvVideo.duration > 0
                                    readonly property real hoverRatio: width > 0
                                        ? Math.max(0, Math.min(1, progressHover.point.position.x / width)) : 0
                                    readonly property real hoverSeconds: hoverRatio * mpvVideo.duration

                                    ModernSlider {
                                        id: progressSlider
                                        anchors.fill: parent
                                        onMedia: true
                                        fillColor: "#ffffff"
                                        from: 0
                                        to: Math.max(1, mpvVideo.duration)
                                        value: playerPage.displayedPlaybackPosition
                                        onPressedChanged: {
                                            if (pressed) {
                                                playerPage.beginProgressSeek(value)
                                            } else {
                                                playerPage.commitProgressSeek()
                                            }
                                        }
                                        onMoved: playerPage.updateProgressSeek(value)
                                    }

                                    HoverHandler {
                                        id: progressHover
                                        onHoveredChanged: if (hovered) playerPage.revealControls()
                                    }

                                    Rectangle {
                                        visible: progressTrackContainer.seekable
                                            && (progressHover.hovered || progressSlider.pressed)
                                        x: Math.max(0, Math.min(progressTrackContainer.width - width,
                                            (progressSlider.pressed ? progressSlider.visualPosition : progressTrackContainer.hoverRatio)
                                            * progressTrackContainer.width - width / 2))
                                        y: -15
                                        width: hoverTimeText.implicitWidth + 12
                                        height: 18
                                        radius: 6
                                        color: "#eb14151a"
                                        border.width: 1
                                        border.color: "#29ffffff"

                                        Label {
                                            id: hoverTimeText
                                            anchors.centerIn: parent
                                            text: playerPage.formatTime(progressSlider.pressed
                                                ? playerPage.displayedPlaybackPosition
                                                : progressTrackContainer.hoverSeconds)
                                            color: "#ffffff"
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                }

                                // Right time readout: live pill for IPTV or clickable remaining/total time
                                Rectangle {
                                    visible: appViewModel.iptvPlaybackActive && mpvVideo.duration <= 0
                                    implicitWidth: liveTagRow.implicitWidth + 12
                                    implicitHeight: 20
                                    radius: 10
                                    color: "#2eff453a"

                                    Row {
                                        id: liveTagRow
                                        anchors.centerIn: parent
                                        spacing: 5
                                        Rectangle {
                                            width: 6
                                            height: 6
                                            radius: 3
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: "#ff453a"
                                        }
                                        Label {
                                            text: "LIVE"
                                            color: "#ffffff"
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                        }
                                    }
                                }

                                Button {
                                    id: remainingTimeToggle
                                    visible: !(appViewModel.iptvPlaybackActive && mpvVideo.duration <= 0)
                                    padding: 0
                                    leftPadding: 4
                                    rightPadding: 4
                                    Layout.preferredWidth: mpvVideo.duration >= 3600 ? 64 : 52
                                    implicitHeight: 22
                                    hoverEnabled: true

                                    contentItem: Label {
                                        id: remainingTimeLabel
                                        text: playerPage.showRemainingTime && mpvVideo.duration > 0
                                            ? "-" + playerPage.formatTime(Math.max(0, mpvVideo.duration - playerPage.displayedPlaybackPosition))
                                            : playerPage.formatTime(mpvVideo.duration)
                                        color: remainingTimeToggle.hovered ? "#ffffff" : "#ccffffff"
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        horizontalAlignment: Text.AlignLeft
                                        verticalAlignment: Text.AlignVCenter
                                    }

                                    background: Rectangle {
                                        radius: 6
                                        color: remainingTimeToggle.hovered ? "#1affffff" : "transparent"
                                    }

                                    onClicked: {
                                        playerPage.showRemainingTime = !playerPage.showRemainingTime
                                        playerPage.revealControls()
                                    }
                                }
                            }
                        }

                        // Row 2: Balanced 3-zone Apple control strip (Left: Volume | Center: Transport | Right: Tools)
                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 46

                            // Left: Speaker mute button + sleek volume slider
                            RowLayout {
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                PlayerChromeButton {
                                    iconOnly: true
                                    iconKind: playerPage.volumeIconKind()
                                    Accessible.name: t("player.volume")
                                    onClicked: playerPage.toggleMute()
                                }

                                ModernSlider {
                                    Layout.preferredWidth: 92
                                    onMedia: true
                                    compactHandle: true
                                    fillColor: "#ffffff"
                                    from: 0
                                    to: 100
                                    value: mpvVideo.volume
                                    onMoved: mpvVideo.setVolume(value)
                                }
                            }

                            // Center: True optically centered transport cluster
                            Row {
                                anchors.centerIn: parent
                                spacing: 14

                                PlayerTransportButton {
                                    anchors.verticalCenter: parent.verticalCenter
                                    iconKind: "rewind15"
                                    Accessible.name: t("action.rewind15")
                                    onClicked: {
                                        mpvVideo.seekRelative(-15)
                                        playerPage.beginSeekLoading()
                                        appViewModel.reportPlaybackProgress(Math.max(0, mpvVideo.position - 15), mpvVideo.duration, mpvVideo.paused)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerTransportButton {
                                    anchors.verticalCenter: parent.verticalCenter
                                    primaryAction: true
                                    iconKind: mpvVideo.paused ? "play" : "pause"
                                    Accessible.name: mpvVideo.paused ? t("action.resume") : t("action.pause")
                                    onClicked: {
                                        mpvVideo.togglePause()
                                        appViewModel.reportPlaybackProgress(mpvVideo.position, mpvVideo.duration, mpvVideo.paused)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerTransportButton {
                                    anchors.verticalCenter: parent.verticalCenter
                                    iconKind: "forward15"
                                    Accessible.name: t("action.forward15")
                                    onClicked: {
                                        mpvVideo.seekRelative(15)
                                        playerPage.beginSeekLoading()
                                        appViewModel.reportPlaybackProgress(mpvVideo.position + 15, mpvVideo.duration, mpvVideo.paused)
                                        playerPage.revealControls()
                                    }
                                }
                            }

                            // Right: Clean icon-first Infuse toolbar (Tracks · Speed · Info | PiP · Fullscreen)
                            RowLayout {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 3

                                PlayerChromeButton {
                                    visible: appViewModel.iptvPlaybackActive
                                    iconOnly: true
                                    implicitWidth: 34
                                    iconKind: "channels"
                                    active: playerPage.iptvChannelListVisible
                                    Accessible.name: t("iptv.playerChannels")
                                    onClicked: {
                                        playerPage.openIptvChannelList()
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: iptvStreamButton
                                    objectName: "iptvStreamButton"
                                    visible: appViewModel.iptvPlaybackActive
                                    iconOnly: true
                                    implicitWidth: 34
                                    iconKind: "streamQuality"
                                    active: playerPage.trackMenuVisible && playerPage.trackMenuMode === "iptv"
                                    enabled: appViewModel.iptvPlaybackStreams.length > 0
                                    Accessible.name: t("iptv.playbackStreams")
                                    onClicked: {
                                        playerPage.openTrackMenu("iptv", iptvStreamButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: subtitleTrackButton
                                    iconOnly: true
                                    implicitWidth: 34
                                    iconKind: "subtitles"
                                    active: playerPage.trackMenuVisible && playerPage.trackMenuMode === "subtitle"
                                    Accessible.name: t("player.subtitles")
                                    onClicked: {
                                        playerPage.openTrackMenu("subtitle", subtitleTrackButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: audioTrackButton
                                    iconOnly: true
                                    implicitWidth: 34
                                    iconKind: "audioTrack"
                                    active: playerPage.trackMenuVisible && playerPage.trackMenuMode === "audio"
                                    enabled: mpvVideo.audioTracks.count > 0
                                    Accessible.name: t("player.audio")
                                    onClicked: {
                                        playerPage.openTrackMenu("audio", audioTrackButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: speedButton
                                    readonly property bool customSpeed: Math.abs(mpvVideo.speed - 1.0) >= 0.01
                                    iconOnly: !customSpeed
                                    flatRest: true
                                    implicitWidth: customSpeed ? 48 : 34
                                    leftPadding: customSpeed ? 6 : 0
                                    rightPadding: customSpeed ? 6 : 0
                                    iconKind: customSpeed ? "" : "speed"
                                    text: customSpeed ? playerPage.speedLabel(mpvVideo.speed) : ""
                                    active: (playerPage.trackMenuVisible && playerPage.trackMenuMode === "speed") || customSpeed
                                    Accessible.name: t("player.currentSpeed") + " " + playerPage.speedLabel(mpvVideo.speed)
                                    onClicked: {
                                        playerPage.openTrackMenu("speed", speedButton)
                                        playerPage.revealControls()
                                    }
                                }

                                PlayerChromeButton {
                                    id: infoTrackButton
                                    iconOnly: true
                                    implicitWidth: 34
                                    iconKind: "info"
                                    active: playerPage.videoInfoVisible && !playerPage.infoFromTop
                                    Accessible.name: t("player.info")
                                    onClicked: playerPage.openVideoInfo(infoTrackButton, false)
                                }

                                Rectangle {
                                    Layout.preferredWidth: 1
                                    Layout.preferredHeight: 16
                                    Layout.leftMargin: 3
                                    Layout.rightMargin: 3
                                    color: "#24ffffff"
                                }

                                PlayerChromeButton {
                                    objectName: "miniPlayerButton"
                                    visible: mpvVideo.pictureInPictureSupported
                                    iconOnly: true
                                    implicitWidth: 34
                                    iconKind: "pip"
                                    Accessible.name: t("action.pictureInPicture")
                                    onClicked: playerPage.openMiniPlayer()
                                }

                                PlayerChromeButton {
                                    iconOnly: true
                                    implicitWidth: 34
                                    iconKind: playerPage.immersive ? "exitFullscreen" : "fullscreen"
                                    Accessible.name: playerPage.immersive ? t("action.exitFullscreen") : t("action.fullscreen")
                                    onClicked: playerPage.toggleFullscreen()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    component LocalMediaPage: Item {
        id: localMediaPage

        ColumnLayout {
            anchors.fill: parent
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                SectionHeader {
                    Layout.fillWidth: true
                    title: appViewModel.localMediaDirectoryOpen
                        ? appViewModel.localMediaRootName : t("local.foldersTitle")
                    subtitle: appViewModel.localMediaDirectoryOpen
                        ? appViewModel.localMediaCurrentPath : t("local.foldersSubtitle")
                }

                ModernButton {
                    text: t("action.refresh")
                    enabled: !appViewModel.localMediaLoading
                    onClicked: appViewModel.refreshLocalMediaDirectory()
                }

                ModernButton {
                    text: appViewModel.localMediaDirectoryOpen
                        ? t("local.back") : t("local.addFolder")
                    accent: !appViewModel.localMediaDirectoryOpen
                    enabled: !appViewModel.localMediaLoading
                    onClicked: {
                        if (appViewModel.localMediaDirectoryOpen) {
                            appViewModel.localMediaBack()
                        } else {
                            appViewModel.chooseLocalMediaFolder()
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                ListView {
                    id: localRootList
                    anchors.fill: parent
                    visible: !appViewModel.localMediaDirectoryOpen
                    enabled: !appViewModel.localMediaLoading
                    model: visible ? appViewModel.localMediaRoots : null
                    spacing: 10
                    clip: true

                    delegate: Rectangle {
                        width: localRootList.width
                        height: 82
                        radius: 10
                        color: rootMouse.containsMouse ? theme.elevatedHover : theme.elevated
                        border.color: model.available ? theme.border : root.withAlpha(theme.warning, 0.62)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 12

                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                MouseArea {
                                    id: rootMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: model.available
                                    onClicked: appViewModel.openLocalMediaRoot(index)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 13

                                    ServiceTypeIcon {
                                        Layout.preferredWidth: 46
                                        Layout.preferredHeight: 46
                                        serviceType: "Local"
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4

                                        Label {
                                            Layout.fillWidth: true
                                            text: model.name
                                            color: theme.text
                                            font.pixelSize: 15
                                            font.bold: true
                                            elide: Text.ElideRight
                                        }

                                        MutedText {
                                            Layout.fillWidth: true
                                            text: model.path
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    ServiceStatusChip {
                                        text: model.available ? t("local.available") : t("local.unavailable")
                                        accentColor: model.available ? theme.success : theme.warning
                                    }
                                }
                            }

                            ModernButton {
                                text: t("local.remove")
                                onClicked: appViewModel.deleteLocalMediaRoot(index)
                            }
                        }
                    }
                }

                ListView {
                    id: localItemList
                    anchors.fill: parent
                    visible: appViewModel.localMediaDirectoryOpen
                    enabled: !appViewModel.localMediaLoading
                    opacity: appViewModel.localMediaLoading ? 0.32 : 1
                    model: visible ? appViewModel.localMediaItems : null
                    spacing: 8
                    clip: true
                    cacheBuffer: 500
                    reuseItems: true
                    pixelAligned: true

                    delegate: Rectangle {
                        width: localItemList.width
                        height: 70
                        radius: 9
                        color: itemMouse.containsMouse ? theme.elevatedHover : theme.elevated
                        border.color: itemMouse.containsMouse
                            ? root.withAlpha(theme.primary, 0.66) : theme.border

                        MouseArea {
                            id: itemMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: appViewModel.openLocalMediaItem(index)
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 15
                            anchors.rightMargin: 15
                            spacing: 14

                            Rectangle {
                                Layout.preferredWidth: 40
                                Layout.preferredHeight: 40
                                radius: 10
                                color: root.withAlpha(theme.primary, darkTheme ? 0.20 : 0.11)
                                border.color: root.withAlpha(theme.primary, 0.38)

                                Label {
                                    anchors.centerIn: parent
                                    text: model.directory ? "▰" : "▶"
                                    color: theme.primary
                                    font.pixelSize: model.directory ? 20 : 16
                                    font.bold: true
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Label {
                                    Layout.fillWidth: true
                                    text: model.name
                                    color: theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                    elide: Text.ElideRight
                                }

                                MutedText {
                                    Layout.fillWidth: true
                                    text: model.directory
                                        ? t("local.folder")
                                        : t("local.video") + "  ·  " + root.formatBytes(model.bytes)
                                            + "  ·  " + Qt.formatDateTime(model.lastModified, "yyyy-MM-dd HH:mm")
                                    elide: Text.ElideRight
                                }
                            }

                            Label {
                                text: model.directory ? "›" : "▶"
                                color: theme.primary
                                font.pixelSize: 20
                            }
                        }

                        Behavior on color { ColorAnimation { duration: 120 } }
                    }

                    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    visible: !appViewModel.localMediaLoading
                        && (appViewModel.localMediaDirectoryOpen
                            ? appViewModel.localMediaItems.count === 0
                            : appViewModel.localMediaRoots.count === 0)
                    spacing: 10

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: appViewModel.localMediaDirectoryOpen
                            ? t("local.noVideos") : t("local.noFolders")
                        color: theme.text
                        font.pixelSize: 20
                        font.bold: true
                    }

                    MutedText {
                        Layout.alignment: Qt.AlignHCenter
                        text: appViewModel.localMediaDirectoryOpen
                            ? t("local.noVideosHint") : t("local.noFoldersHint")
                    }

                    ModernButton {
                        visible: !appViewModel.localMediaDirectoryOpen
                        Layout.alignment: Qt.AlignHCenter
                        text: t("local.addFolder")
                        accent: true
                        onClicked: appViewModel.chooseLocalMediaFolder()
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    visible: appViewModel.localMediaLoading
                    color: root.darkTheme ? "#d90f1217" : "#ddf5f7fb"
                    z: 10

                    MouseArea { anchors.fill: parent }

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 10

                        LoadingSpinner {
                            Layout.alignment: Qt.AlignHCenter
                            running: parent.parent.visible
                            implicitWidth: 44
                            implicitHeight: 44
                        }

                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: t("local.loading")
                            color: theme.text
                            font.pixelSize: 18
                            font.bold: true
                        }
                    }
                }
            }
        }
    }

    component LinkPlaybackPage: Flickable {
        id: linkPlaybackFlick
        contentWidth: width
        contentHeight: linkPlaybackColumn.implicitHeight
        clip: true

        onVisibleChanged: {
            if (visible) {
                Qt.callLater(linkAddressField.forceActiveFocus)
            }
        }

        ColumnLayout {
            id: linkPlaybackColumn
            width: linkPlaybackFlick.width
            spacing: 18

            SectionHeader {
                Layout.fillWidth: true
                title: t("link.formTitle")
                subtitle: t("link.formSubtitle")
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.maximumWidth: 760
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: linkForm.implicitHeight + 48
                radius: 16
                color: theme.elevated
                border.color: theme.border

                ColumnLayout {
                    id: linkForm
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 24
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        ServiceTypeIcon {
                            Layout.preferredWidth: 54
                            Layout.preferredHeight: 54
                            serviceType: "Link"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3

                            Label {
                                Layout.fillWidth: true
                                text: t("link.title")
                                color: theme.text
                                font.pixelSize: 19
                                font.bold: true
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: t("link.protocols")
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: t("link.address")
                        color: theme.text
                        font.pixelSize: 13
                        font.bold: true
                    }

                    ModernTextField {
                        id: linkAddressField
                        Layout.fillWidth: true
                        placeholderText: t("link.placeholder")
                        text: appViewModel.linkPlaybackAddress
                        selectByMouse: true
                        onTextChanged: appViewModel.linkPlaybackAddress = text
                        onAccepted: appViewModel.playLink()
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        MutedText {
                            Layout.fillWidth: true
                            text: t("link.historyStorage")
                            wrapMode: Text.WordWrap
                        }

                        ModernButton {
                            text: t("link.playNow")
                            accent: true
                            enabled: linkAddressField.text.trim().length > 0
                            onClicked: appViewModel.playLink()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: linkHint.implicitHeight + 22
                        radius: 10
                        color: root.withAlpha(root.serviceAccentColor("Link"), darkTheme ? 0.12 : 0.08)
                        border.color: root.withAlpha(root.serviceAccentColor("Link"), 0.34)

                        MutedText {
                            id: linkHint
                            anchors.fill: parent
                            anchors.margins: 11
                            text: t("link.supportedHint")
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            SectionHeader {
                Layout.fillWidth: true
                Layout.maximumWidth: 900
                Layout.alignment: Qt.AlignHCenter
                title: t("link.historyTitle")
                subtitle: t("link.historySubtitle")
            }

            ListView {
                id: linkHistoryList
                Layout.fillWidth: true
                Layout.maximumWidth: 900
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: contentHeight
                visible: appViewModel.linkPlaybackHistory.count > 0
                interactive: false
                spacing: 8
                clip: false
                model: appViewModel.linkPlaybackHistory
                section.property: "playedDate"
                section.criteria: ViewSection.FullString
                section.delegate: Item {
                    required property string section
                    width: linkHistoryList.width
                    height: 36

                    Label {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        text: section
                        color: theme.muted
                        font.pixelSize: 13
                        font.bold: true
                        elide: Text.ElideRight
                    }
                }

                delegate: Rectangle {
                    required property string recordId
                    required property string displayName
                    required property string displayAddress
                    required property string playedTime
                    required property bool privacyMode

                    width: linkHistoryList.width
                    height: 84
                    radius: 12
                    color: linkHistoryMouse.containsMouse ? theme.elevatedHover : theme.elevated
                    border.color: linkHistoryMouse.containsMouse ? theme.primary : theme.border

                    MouseArea {
                        id: linkHistoryMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: appViewModel.playLinkHistory(recordId)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 12

                        ServiceTypeIcon {
                            Layout.preferredWidth: 44
                            Layout.preferredHeight: 44
                            serviceType: "Link"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 7

                                Label {
                                    Layout.fillWidth: true
                                    text: displayName
                                    color: theme.text
                                    font.pixelSize: 15
                                    font.bold: true
                                    elide: Text.ElideRight
                                }

                                Label {
                                    visible: privacyMode
                                    text: t("globalHistory.privateBadge")
                                    color: theme.primary
                                    font.pixelSize: 10
                                    font.bold: true
                                }
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: displayAddress
                                elide: Text.ElideMiddle
                            }
                        }

                        MutedText {
                            text: playedTime
                            font.pixelSize: 12
                        }

                        ModernButton {
                            text: t("link.playAgain")
                            onClicked: appViewModel.playLinkHistory(recordId)
                        }

                        ModernButton {
                            text: t("link.deleteHistory")
                            danger: true
                            onClicked: appViewModel.deleteLinkPlaybackHistory(recordId)
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.maximumWidth: 900
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: 128
                visible: appViewModel.linkPlaybackHistory.count === 0
                radius: 12
                color: theme.elevated
                border.color: theme.border

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 8

                    ServiceTypeIcon {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 44
                        serviceType: "Link"
                    }

                    MutedText {
                        Layout.alignment: Qt.AlignHCenter
                        text: t("link.historyEmpty")
                    }
                }
            }

            Item { Layout.preferredHeight: 8 }
        }
    }

    component GlobalHistoryPage: Flickable {
        id: globalHistoryFlick
        contentWidth: width
        contentHeight: globalHistoryColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollIndicator.vertical: ScrollIndicator {}

        property var sourceFilters: [
            { value: "All", labelKey: "globalHistory.filterAll" },
            { value: "Emby", labelKey: "globalHistory.sourceEmby" },
            { value: "Jellyfin", labelKey: "globalHistory.sourceJellyfin" },
            { value: "WebDAV", labelKey: "globalHistory.sourceWebDav" },
            { value: "IPTV", labelKey: "globalHistory.sourceIptv" },
            { value: "Local", labelKey: "globalHistory.sourceLocal" },
            { value: "Link", labelKey: "globalHistory.sourceLink" }
        ]

        function sourceLabel(sourceType) {
            switch (String(sourceType).toLowerCase()) {
            case "emby": return t("globalHistory.sourceEmby")
            case "jellyfin": return t("globalHistory.sourceJellyfin")
            case "webdav": return t("globalHistory.sourceWebDav")
            case "iptv": return t("globalHistory.sourceIptv")
            case "local": return t("globalHistory.sourceLocal")
            case "link": return t("globalHistory.sourceLink")
            default: return sourceType
            }
        }

        ColumnLayout {
            id: globalHistoryColumn
            width: globalHistoryFlick.width
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SectionHeader {
                    Layout.fillWidth: true
                    title: t("globalHistory.recentTitle")
                    subtitle: t("globalHistory.recentSubtitle")
                }

                ModernButton {
                    text: t("globalHistory.manageByDay")
                    enabled: !appViewModel.globalHistoryLoading
                    onClicked: globalHistoryManagementDialog.open()
                }

                IconButton {
                    text: "↻"
                    font.pixelSize: 20
                    enabled: !appViewModel.globalHistoryLoading
                    ToolTip.visible: hovered
                    ToolTip.text: t("action.refresh")
                    onClicked: appViewModel.refreshGlobalHistory()
                }
            }

            Flickable {
                id: globalHistoryFilterFlick
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                contentWidth: globalHistoryFilters.implicitWidth
                contentHeight: height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.HorizontalFlick

                Row {
                    id: globalHistoryFilters
                    height: parent.height
                    spacing: 7

                    Repeater {
                        model: globalHistoryFlick.sourceFilters

                        delegate: Button {
                            id: historyFilterButton
                            required property var modelData
                            readonly property bool selected: appViewModel.globalHistoryFilter.toLowerCase()
                                === String(modelData.value).toLowerCase()
                            height: 36
                            width: Math.max(68, historyFilterLabel.implicitWidth + 26)
                            leftPadding: 13
                            rightPadding: 13
                            onClicked: appViewModel.globalHistoryFilter = modelData.value

                            contentItem: Label {
                                id: historyFilterLabel
                                text: t(historyFilterButton.modelData.labelKey)
                                color: historyFilterButton.selected ? "#ffffff" : theme.text
                                font.pixelSize: 13
                                font.bold: historyFilterButton.selected
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }

                            background: Rectangle {
                                radius: 8
                                color: historyFilterButton.selected
                                    ? root.serviceAccentColor("History")
                                    : historyFilterButton.hovered ? theme.elevatedHover : theme.elevated
                                border.color: historyFilterButton.selected
                                    ? root.serviceAccentColor("History")
                                    : historyFilterButton.hovered ? root.withAlpha(root.serviceAccentColor("History"), 0.72)
                                    : theme.border
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 24
                spacing: 8

                Label {
                    text: t("globalHistory.recordCount").arg(appViewModel.globalPlaybackHistory.count)
                    color: theme.muted
                    font.pixelSize: 13
                    font.bold: true
                }

                Rectangle {
                    visible: appViewModel.privacyMode
                    Layout.preferredWidth: globalHistoryPrivacyLabel.implicitWidth + 16
                    Layout.preferredHeight: 22
                    radius: 7
                    color: root.withAlpha(theme.primary, darkTheme ? 0.20 : 0.11)
                    border.color: root.withAlpha(theme.primary, 0.48)

                    Label {
                        id: globalHistoryPrivacyLabel
                        anchors.centerIn: parent
                        text: t("globalHistory.privateIncluded")
                        color: theme.primary
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                Item { Layout.fillWidth: true }

                LoadingSpinner {
                    visible: appViewModel.globalHistoryLoading && appViewModel.globalPlaybackHistory.count > 0
                    running: visible
                    implicitWidth: 22
                    implicitHeight: 22
                }
            }

            ListView {
                id: globalHistoryList
                Layout.fillWidth: true
                Layout.preferredHeight: contentHeight
                visible: appViewModel.globalPlaybackHistory.count > 0
                interactive: false
                spacing: 9
                clip: false
                model: appViewModel.globalPlaybackHistory
                section.property: "playedDate"
                section.criteria: ViewSection.FullString
                section.delegate: Item {
                    required property string section
                    width: globalHistoryList.width
                    height: 38

                    Label {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        text: root.formatHistoryDate(section)
                        color: theme.muted
                        font.pixelSize: 13
                        font.bold: true
                        elide: Text.ElideRight
                    }
                }

                delegate: Rectangle {
                    id: globalHistoryRow
                    required property string recordId
                    required property string sourceType
                    required property string serviceName
                    required property string title
                    required property string subtitle
                    required property string displayTarget
                    required property string playedTime
                    required property real positionSeconds
                    required property real durationSeconds
                    required property real progress
                    required property bool completed
                    required property bool privacyMode
                    required property bool available
                    readonly property color accentColor: root.serviceAccentColor(sourceType)

                    width: globalHistoryList.width
                    height: 126
                    radius: 8
                    color: globalHistoryMouse.containsMouse ? theme.elevatedHover : theme.elevated
                    border.color: !available ? root.withAlpha(theme.danger, 0.50)
                        : globalHistoryMouse.containsMouse ? root.withAlpha(accentColor, 0.78) : theme.border
                    opacity: available ? 1.0 : 0.76

                    Behavior on color { ColorAnimation { duration: 120 } }
                    Behavior on border.color { ColorAnimation { duration: 120 } }

                    MouseArea {
                        id: globalHistoryMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: globalHistoryRow.available
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: appViewModel.playGlobalHistory(globalHistoryRow.recordId)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 13

                        ServiceTypeIcon {
                            Layout.preferredWidth: 48
                            Layout.preferredHeight: 48
                            Layout.alignment: Qt.AlignTop
                            serviceType: globalHistoryRow.sourceType
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                text: globalHistoryRow.title
                                color: theme.text
                                font.pixelSize: 16
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 7

                                Rectangle {
                                    Layout.preferredWidth: globalHistorySourceLabel.implicitWidth + 14
                                    Layout.preferredHeight: 21
                                    radius: 7
                                    color: root.withAlpha(globalHistoryRow.accentColor, darkTheme ? 0.20 : 0.11)
                                    border.color: root.withAlpha(globalHistoryRow.accentColor, 0.46)

                                    Label {
                                        id: globalHistorySourceLabel
                                        anchors.centerIn: parent
                                        text: globalHistoryFlick.sourceLabel(globalHistoryRow.sourceType)
                                        color: globalHistoryRow.accentColor
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                }

                                MutedText {
                                    Layout.fillWidth: true
                                    text: globalHistoryRow.subtitle.length > 0 && globalHistoryRow.serviceName.length > 0
                                        ? globalHistoryRow.subtitle + " · " + globalHistoryRow.serviceName
                                        : globalHistoryRow.subtitle.length > 0 ? globalHistoryRow.subtitle : globalHistoryRow.serviceName
                                    elide: Text.ElideRight
                                }

                                Label {
                                    visible: globalHistoryRow.privacyMode
                                    text: t("globalHistory.privateBadge")
                                    color: theme.primary
                                    font.pixelSize: 10
                                    font.bold: true
                                }

                                Label {
                                    visible: !globalHistoryRow.available
                                    text: t("globalHistory.unavailable")
                                    color: theme.danger
                                    font.pixelSize: 10
                                    font.bold: true
                                }
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: globalHistoryRow.displayTarget
                                font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 20
                                spacing: 10

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 120
                                    Layout.preferredHeight: 4
                                    radius: 2
                                    color: theme.border

                                    Rectangle {
                                        width: parent.width * (globalHistoryRow.completed ? 1
                                            : Math.max(0, Math.min(1, globalHistoryRow.progress)))
                                        height: parent.height
                                        radius: parent.radius
                                        color: globalHistoryRow.accentColor
                                    }
                                }

                                Label {
                                    Layout.preferredWidth: 118
                                    Layout.minimumWidth: 118
                                    Layout.maximumWidth: 118
                                    text: globalHistoryRow.completed
                                        ? t("globalHistory.completed")
                                        : globalHistoryRow.positionSeconds > 0
                                            ? t("globalHistory.resumeAt").arg(root.formatPlaybackTime(globalHistoryRow.positionSeconds))
                                            : t("globalHistory.started")
                                    color: globalHistoryRow.completed ? theme.success : theme.muted
                                    font.pixelSize: 11
                                    font.bold: globalHistoryRow.completed
                                    horizontalAlignment: Text.AlignRight
                                    elide: Text.ElideRight
                                }

                                MutedText {
                                    Layout.preferredWidth: 104
                                    Layout.minimumWidth: 104
                                    Layout.maximumWidth: 104
                                    text: globalHistoryRow.durationSeconds > 0
                                        ? root.formatPlaybackTime(globalHistoryRow.positionSeconds)
                                            + " / " + root.formatPlaybackTime(globalHistoryRow.durationSeconds)
                                        : root.formatPlaybackTime(globalHistoryRow.positionSeconds) + " / --:--"
                                    font.pixelSize: 11
                                    horizontalAlignment: Text.AlignRight
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.preferredWidth: 108
                            Layout.minimumWidth: 108
                            Layout.maximumWidth: 108
                            Layout.fillHeight: true
                            spacing: 7

                            MutedText {
                                Layout.alignment: Qt.AlignRight
                                text: globalHistoryRow.playedTime
                                font.pixelSize: 11
                            }

                            Item { Layout.fillHeight: true }

                            ModernButton {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 36
                                text: globalHistoryRow.available
                                    ? (globalHistoryRow.positionSeconds > 0 && !globalHistoryRow.completed
                                        ? t("action.continue") : t("action.play"))
                                    : t("globalHistory.unavailable")
                                enabled: globalHistoryRow.available
                                onClicked: appViewModel.playGlobalHistory(globalHistoryRow.recordId)
                            }

                            IconButton {
                                Layout.alignment: Qt.AlignRight
                                implicitWidth: 34
                                implicitHeight: 30
                                text: "×"
                                danger: true
                                ToolTip.visible: hovered
                                ToolTip.text: t("action.delete")
                                onClicked: appViewModel.deleteGlobalHistory(globalHistoryRow.recordId)
                            }
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 190
                visible: appViewModel.globalPlaybackHistory.count === 0 && !appViewModel.globalHistoryLoading

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 440)
                    spacing: 9

                    ServiceTypeIcon {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 52
                        Layout.preferredHeight: 52
                        serviceType: "History"
                    }

                    Label {
                        Layout.fillWidth: true
                        text: t("globalHistory.empty")
                        color: theme.text
                        font.pixelSize: 17
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }

                    MutedText {
                        Layout.fillWidth: true
                        text: t("globalHistory.emptyHint")
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }
                }
            }

            PageLoadingPanel {
                Layout.alignment: Qt.AlignHCenter
                visible: appViewModel.globalHistoryLoading && appViewModel.globalPlaybackHistory.count === 0
                title: t("globalHistory.loading")
                subtitle: t("globalHistory.loadingHint")
            }

            ModernButton {
                Layout.alignment: Qt.AlignHCenter
                visible: appViewModel.globalHistoryHasMore
                enabled: !appViewModel.globalHistoryLoading
                text: t("globalHistory.loadMore")
                onClicked: appViewModel.loadMoreGlobalHistory()
            }

            Item { Layout.preferredHeight: 8 }
        }
    }

    component IptvPage: Item {
        id: iptvPage

        ColumnLayout {
            id: iptvColumn
            anchors.fill: parent
            spacing: 18

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                SectionHeader {
                    Layout.fillWidth: true
                    title: t("iptv.title")
                    subtitle: appViewModel.iptvChannels.count + " " + t("iptv.channels")
                }

                ModernTextField {
                    Layout.preferredWidth: Math.min(360, Math.max(220, iptvPage.width * 0.34))
                    placeholderText: t("iptv.search")
                    text: appViewModel.iptvSearchText
                    onTextChanged: appViewModel.iptvSearchText = text
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: appViewModel.iptvGroups.length > 0 ? 50 : 0
                visible: appViewModel.iptvGroups.length > 0
                clip: true
                orientation: ListView.Horizontal
                boundsBehavior: Flickable.StopAtBounds
                spacing: 10
                model: appViewModel.iptvGroups

                delegate: SeasonPill {
                    width: Math.min(190, Math.max(92, modelData.length * 9 + 34))
                    height: 40
                    title: modelData === "All" ? t("iptv.allGroups") : modelData
                    selected: modelData === appViewModel.iptvSelectedGroup
                    onActivated: appViewModel.selectIptvGroup(modelData)
                }
            }

            GridView {
                id: iptvGrid
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                cacheBuffer: cellHeight * 3
                reuseItems: true
                pixelAligned: true
                model: appViewModel.iptvChannels
                cellWidth: Math.max(196, width / Math.max(1, Math.floor(width / 214)))
                cellHeight: 176

                // GridView already incubates buffered delegates across frames.
                // Avoid another Loader and opacity animation for every channel.
                delegate: IptvChannelCard {
                    width: iptvGrid.cellWidth - 14
                    height: 164
                    title: model.name
                    groupName: model.groupName
                    logoUrl: model.logoUrl
                    streamCount: model.streamCount
                    resolution: model.resolution
                    onActivated: appViewModel.playIptvChannel(index)
                }
            }

            MutedText {
                Layout.fillWidth: true
                visible: appViewModel.iptvChannels.count === 0 && !appViewModel.loading
                text: t("iptv.noChannels")
            }
        }
    }

    component TransfersPage: Item {
        id: transfersPage
        property bool showingDetails: appViewModel.selectedTransferGroupId.length > 0
        property var visibleModel: showingDetails
            ? appViewModel.transferDetailTasks
            : appViewModel.transferTasks

        function filterLabel(filter) {
            switch (filter) {
            case "incomplete": return t("transfers.filterIncomplete")
            case "completed": return t("transfers.filterCompleted")
            case "failed": return t("transfers.filterFailed")
            case "canceled": return t("transfers.filterCanceled")
            default: return t("transfers.filterAll")
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                IconButton {
                    visible: transfersPage.showingDetails
                    text: "\u2039"
                    onClicked: appViewModel.closeTransferGroup()
                    ToolTip.visible: hovered
                    ToolTip.text: t("transfers.title")
                }

                SectionHeader {
                    Layout.fillWidth: true
                    title: transfersPage.showingDetails
                        ? appViewModel.selectedTransferGroupTitle
                        : t("transfers.title")
                    subtitle: transfersPage.showingDetails
                        ? t("transfers.detailsSubtitle")
                        : t("transfers.subtitle")
                }
                ModernButton {
                    visible: !transfersPage.showingDetails
                        && appViewModel.completedTransferCount + appViewModel.failedTransferCount > 0
                    text: t("transfers.clearFinished")
                    onClicked: appViewModel.clearFinishedTransfers()
                }
                ModernButton {
                    text: t("action.backToServices")
                    onClicked: appViewModel.backToHome()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 76
                spacing: 0

                TransferSummaryBlock {
                    label: t("transfers.pending")
                    value: appViewModel.activeTransferCount.toString()
                    valueColor: appViewModel.activeTransferCount > 0 ? theme.primary : theme.text
                }
                Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 40; color: theme.border }
                TransferSummaryBlock {
                    label: t("transfers.completed")
                    value: appViewModel.completedTransferCount.toString()
                    valueColor: appViewModel.completedTransferCount > 0 ? theme.success : theme.text
                }
                Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 40; color: theme.border }
                TransferSummaryBlock {
                    label: t("transfers.failed")
                    value: appViewModel.failedTransferCount.toString()
                    valueColor: appViewModel.failedTransferCount > 0 ? theme.danger : theme.text
                }
                Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 40; color: theme.border }
                TransferRateSummaryBlock {
                    label: t("transfers.speed")
                    downloadRate: appViewModel.transferDownloadBytesPerSecond
                    uploadRate: appViewModel.transferUploadBytesPerSecond
                }
                Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 54; color: theme.border }
                TransferRateSummaryBlock {
                    label: t("transfers.averageSpeed")
                    downloadRate: appViewModel.transferAverageDownloadBytesPerSecond
                    uploadRate: appViewModel.transferAverageUploadBytesPerSecond
                }
                Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 40; color: theme.border }
                TransferRemainingSummaryBlock {
                }
            }

            Rectangle {
                visible: transfersPage.showingDetails
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                radius: 8
                color: theme.input
                border.color: theme.border

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 3

                    Repeater {
                        model: ["all", "incomplete", "completed", "failed", "canceled"]

                        delegate: TransferFilterButton {
                            Layout.fillWidth: true
                            text: transfersPage.filterLabel(modelData)
                            selected: appViewModel.transferDetailFilter === modelData
                            onClicked: appViewModel.transferDetailFilter = modelData
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                // Two stacked list pages (tasks / group children). Showing details
                // slides the task list out to the left and the folder's children in
                // from the right; leaving slides them back (see VIBEDOCS/WebDAV.md).
                Item {
                    anchors.fill: parent
                    clip: true

                    ListView {
                        id: transferList
                        width: parent.width
                        height: parent.height
                        x: transfersPage.showingDetails ? -width : 0
                        opacity: transfersPage.showingDetails ? 0 : 1
                        enabled: !transfersPage.showingDetails
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 10
                        // reuseItems would pool removed delegates instead of destroying
                        // them, which silently kills the remove transition below.
                        reuseItems: false
                        cacheBuffer: 300
                        model: appViewModel.transferTasks
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: TransferListDelegate {
                            width: ListView.view.width
                        }

                        // "Clear finished" collapses the cleared rows (fade + height
                        // collapse) while the rest glide up (removeRows-driven, so
                        // every removed row animates, not just a reset).
                        remove: Transition {
                            SequentialAnimation {
                                PropertyAction { property: "collapsingToZero"; value: true }
                                NumberAnimation { property: "opacity"; to: 0; duration: 140 }
                                PauseAnimation { duration: 190 }
                            }
                        }
                        removeDisplaced: Transition {
                            NumberAnimation {
                                property: "y"
                                duration: 280
                                easing.type: Easing.OutCubic
                            }
                        }
                        add: Transition {
                            NumberAnimation {
                                property: "opacity"
                                from: 0
                                to: 1
                                duration: 200
                                easing.type: Easing.OutCubic
                            }
                        }

                        Behavior on x { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
                        Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                    }

                    ListView {
                        id: transferDetailList
                        width: parent.width
                        height: parent.height
                        x: transfersPage.showingDetails ? 0 : width
                        opacity: transfersPage.showingDetails ? 1 : 0
                        enabled: transfersPage.showingDetails
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 10
                        reuseItems: true
                        cacheBuffer: 300
                        model: appViewModel.transferDetailTasks
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: TransferListDelegate {
                            width: ListView.view.width
                        }

                        Behavior on x { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
                        Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                    }
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 360)
                    visible: transfersPage.visibleModel.count === 0
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: "\u2193"
                        color: theme.subtle
                        font.pixelSize: 34
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Label {
                        Layout.fillWidth: true
                        text: transfersPage.showingDetails
                            ? appViewModel.transferDetailFilter === "all"
                                ? t("transfers.emptyDetails")
                                : t("transfers.emptyFiltered")
                            : t("transfers.empty")
                        color: theme.text
                        font.pixelSize: 16
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                    }
                    MutedText {
                        Layout.fillWidth: true
                        text: transfersPage.showingDetails
                            ? appViewModel.transferDetailFilter === "all"
                                ? t("transfers.detailsSubtitle")
                                : t("transfers.emptyFilteredHint")
                            : t("transfers.emptyHint")
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }

    component HistorySummaryCard: Rectangle {
        property string title: ""
        property string value: ""
        property string subtitle: ""
        property color accentColor: theme.primary

        Layout.fillWidth: true
        Layout.preferredHeight: 116
        radius: 10
        color: theme.elevated
        border.color: theme.border
        clip: true

        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 4
            color: accentColor
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 18
            anchors.rightMargin: 16
            anchors.topMargin: 14
            anchors.bottomMargin: 14
            spacing: 6

            MutedText {
                Layout.fillWidth: true
                text: title
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                text: value
                color: theme.text
                font.pixelSize: 27
                font.bold: true
                elide: Text.ElideRight
            }

            Item { Layout.fillHeight: true }

            MutedText {
                Layout.fillWidth: true
                text: subtitle
                color: theme.subtle
                elide: Text.ElideRight
            }
        }
    }

    component HistoryMetricBlock: ColumnLayout {
        property string label: ""
        property string value: ""
        property color valueColor: theme.text

        spacing: 2

        MutedText {
            Layout.fillWidth: true
            text: label
            color: theme.subtle
            font.pixelSize: 11
            elide: Text.ElideRight
        }

        Label {
            Layout.fillWidth: true
            text: value
            color: valueColor
            font.pixelSize: 14
            font.bold: true
            elide: Text.ElideRight
        }
    }

    component HistoryTrafficMetricBlock: ColumnLayout {
        property string label: ""
        property real bytesIn: 0
        property real bytesOut: 0
        property color valueColor: theme.text

        spacing: 2

        MutedText {
            Layout.fillWidth: true
            text: label
            color: theme.subtle
            font.pixelSize: 11
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Label {
                Layout.fillWidth: true
                text: "↓ " + root.formatBytes(bytesIn)
                color: valueColor
                font.pixelSize: 13
                font.bold: true
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                text: "↑ " + root.formatBytes(bytesOut)
                color: valueColor
                font.pixelSize: 13
                font.bold: true
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
            }
        }
    }

    component HistoryStatRow: Rectangle {
        property string date: ""
        property string serviceName: ""
        property string serviceType: ""
        property real watchSeconds: 0
        property real normalNetworkBytesIn: 0
        property real normalNetworkBytesOut: 0
        property real keepAliveNetworkBytesIn: 0
        property real keepAliveNetworkBytesOut: 0
        readonly property real normalNetworkBytesTotal: normalNetworkBytesIn + normalNetworkBytesOut
        readonly property real keepAliveNetworkBytesTotal: keepAliveNetworkBytesIn + keepAliveNetworkBytesOut
        readonly property real networkBytesInTotal: normalNetworkBytesIn + keepAliveNetworkBytesIn
        readonly property real networkBytesOutTotal: normalNetworkBytesOut + keepAliveNetworkBytesOut
        readonly property real networkBytesTotal: networkBytesInTotal + networkBytesOutTotal
        property bool privacyMode: false

        width: parent ? parent.width : 0
        implicitHeight: 92
        radius: 10
        color: rowMouse.containsMouse ? theme.elevatedHover : theme.elevated
        border.color: rowMouse.containsMouse ? theme.primary : theme.border

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
        }

        RowLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 14

            Rectangle {
                Layout.preferredWidth: 76
                Layout.preferredHeight: 50
                radius: 8
                color: theme.input
                border.color: theme.border

                Label {
                    anchors.centerIn: parent
                    text: root.formatHistoryDate(date)
                    color: theme.text
                    font.pixelSize: 15
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 160
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: serviceType.toLowerCase() === "link"
                            ? t("link.title")
                            : serviceName.length > 0 ? serviceName : t("history.service")
                        color: theme.text
                        font.pixelSize: 16
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        Layout.preferredHeight: 24
                        Layout.minimumWidth: 58
                        Layout.maximumWidth: 96
                        radius: 8
                        color: theme.input
                        border.color: theme.border

                        Label {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            text: serviceType
                            color: theme.muted
                            font.pixelSize: 11
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }

                    Rectangle {
                        visible: privacyMode
                        Layout.preferredHeight: 24
                        Layout.minimumWidth: 76
                        Layout.maximumWidth: 112
                        radius: 8
                        color: theme.primary
                        border.color: theme.primary

                        Label {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            text: t("history.privateBadge")
                            color: "#ffffff"
                            font.pixelSize: 11
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 14

                    HistoryMetricBlock {
                        Layout.fillWidth: true
                        label: t("history.watch")
                        value: root.formatDuration(watchSeconds)
                        valueColor: theme.primary
                    }

                    HistoryTrafficMetricBlock {
                        Layout.fillWidth: true
                        label: t("history.normalTraffic")
                        bytesIn: normalNetworkBytesIn
                        bytesOut: normalNetworkBytesOut
                    }

                    HistoryTrafficMetricBlock {
                        Layout.fillWidth: true
                        label: t("history.keepAliveTraffic")
                        bytesIn: keepAliveNetworkBytesIn
                        bytesOut: keepAliveNetworkBytesOut
                        valueColor: keepAliveNetworkBytesTotal > 0 ? theme.warning : theme.text
                    }
                }
            }

            ColumnLayout {
                Layout.preferredWidth: 176
                spacing: 3

                MutedText {
                    Layout.fillWidth: true
                    text: t("history.totalTraffic")
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                }

                Label {
                    Layout.fillWidth: true
                    text: root.formatBytes(networkBytesTotal)
                    color: theme.text
                    font.pixelSize: 16
                    font.bold: true
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                }

                MutedText {
                    Layout.fillWidth: true
                    text: root.formatTrafficSplit(networkBytesInTotal, networkBytesOutTotal)
                    horizontalAlignment: Text.AlignRight
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
        }
    }

    component HistoryPage: Flickable {
        id: historyFlick
        contentWidth: width
        contentHeight: historyColumn.implicitHeight
        clip: true

        ColumnLayout {
            id: historyColumn
            width: historyFlick.width
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SectionHeader {
                    Layout.fillWidth: true
                    title: t("history.title")
                    subtitle: t("history.retention").arg(appViewModel.historyRetentionDays)
                }

                ModernButton {
                    text: t("action.refresh")
                    enabled: !appViewModel.loading
                    onClicked: appViewModel.refreshHistoryStats()
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: bindingOptimizer.calculateColumns(historyFlick.width, [
                    {width: 760, columns: 1},
                    {width: 1180, columns: 2},
                    {width: 9999, columns: 3}
                ])
                columnSpacing: 12
                rowSpacing: 12

                HistorySummaryCard {
                    title: t("history.totalWatch")
                    value: root.formatDuration(appViewModel.historyTotalWatchSeconds)
                    subtitle: t("history.watch")
                    accentColor: theme.primary
                }

                HistorySummaryCard {
                    title: t("history.totalDownload")
                    value: root.formatBytes(appViewModel.historyTotalNetworkBytesIn)
                    subtitle: t("history.traffic")
                    accentColor: theme.success
                }

                HistorySummaryCard {
                    title: t("history.totalUpload")
                    value: root.formatBytes(appViewModel.historyTotalNetworkBytesOut)
                    subtitle: t("history.traffic")
                    accentColor: theme.primary
                }

                HistorySummaryCard {
                    title: t("history.normalTraffic")
                    value: root.formatBytes(appViewModel.historyNormalNetworkBytes)
                    subtitle: root.formatTrafficSplit(appViewModel.historyNormalNetworkBytesIn,
                        appViewModel.historyNormalNetworkBytesOut)
                    accentColor: theme.success
                }

                HistorySummaryCard {
                    title: t("history.keepAliveTraffic")
                    value: root.formatBytes(appViewModel.historyKeepAliveNetworkBytes)
                    subtitle: root.formatTrafficSplit(appViewModel.historyKeepAliveNetworkBytesIn,
                        appViewModel.historyKeepAliveNetworkBytesOut)
                    accentColor: theme.warning
                }

                HistorySummaryCard {
                    title: t("history.totalTraffic")
                    value: root.formatBytes(appViewModel.historyTotalNetworkBytes)
                    subtitle: root.formatTrafficSplit(appViewModel.historyTotalNetworkBytesIn,
                        appViewModel.historyTotalNetworkBytesOut)
                    accentColor: theme.text
                }
            }

            SectionHeader {
                Layout.fillWidth: true
                title: t("history.dailyRecords")
                subtitle: (appViewModel.privacyMode ? t("history.subtitlePrivacy") : t("history.subtitle"))
                    .arg(appViewModel.historyRetentionDays)
            }

            ListView {
                id: historyList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(180, contentHeight + 4)
                visible: appViewModel.usageStats.count > 0
                interactive: false
                spacing: 10
                clip: false
                model: appViewModel.usageStats
                section.property: "date"
                section.criteria: ViewSection.FullString
                section.delegate: Item {
                    required property string section
                    width: historyList.width
                    height: 34

                    Label {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        text: root.formatHistoryDate(section)
                        color: theme.muted
                        font.pixelSize: 13
                        font.bold: true
                        elide: Text.ElideRight
                    }
                }
                delegate: HistoryStatRow {
                    width: historyList.width
                    date: model.date
                    serviceName: model.serviceName
                    serviceType: model.serviceType
                    watchSeconds: model.watchSeconds
                    normalNetworkBytesIn: model.networkBytesIn
                    normalNetworkBytesOut: model.networkBytesOut
                    keepAliveNetworkBytesIn: model.keepAliveNetworkBytesIn
                    keepAliveNetworkBytesOut: model.keepAliveNetworkBytesOut
                    privacyMode: model.privacyMode
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                visible: appViewModel.usageStats.count === 0
                radius: 10
                color: theme.elevated
                border.color: theme.border

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 420)
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: t("history.empty")
                        color: theme.text
                        font.pixelSize: 17
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }

                    MutedText {
                        Layout.fillWidth: true
                        text: t("history.retention").arg(appViewModel.historyRetentionDays)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }

    component ScheduledTasksPage: Flickable {
        id: scheduledTasksFlick
        contentWidth: width
        contentHeight: scheduledTasksColumn.implicitHeight
        clip: true

        function statusTitle() {
            switch (appViewModel.scheduledPlaybackStatus) {
            case "waiting": return t("schedule.statusWaiting")
            case "starting": return t("schedule.statusStarting")
            case "playing": return t("schedule.statusPlaying")
            case "completed": return t("schedule.statusCompleted")
            case "error": return t("schedule.statusError")
            default: return t("schedule.statusIdle")
            }
        }

        function statusColor() {
            switch (appViewModel.scheduledPlaybackStatus) {
            case "playing": return theme.success
            case "waiting": return theme.warning
            case "starting": return theme.primary
            case "error": return theme.danger
            default: return theme.subtle
            }
        }

        ColumnLayout {
            id: scheduledTasksColumn
            width: scheduledTasksFlick.width
            spacing: 20

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: statusContent.implicitHeight + 30
                radius: 8
                color: theme.surface
                border.color: scheduledTasksFlick.statusColor()

                ColumnLayout {
                    id: statusContent
                    anchors.fill: parent
                    anchors.margins: 15
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Rectangle {
                            Layout.preferredWidth: 12
                            Layout.preferredHeight: 12
                            radius: 6
                            color: scheduledTasksFlick.statusColor()
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3

                            Label {
                                Layout.fillWidth: true
                                text: scheduledTasksFlick.statusTitle()
                                color: theme.text
                                font.pixelSize: 17
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: appViewModel.scheduledPlaybackStatus === "error"
                                    ? appViewModel.scheduledPlaybackError
                                    : appViewModel.scheduledPlaybackMediaName.length > 0
                                        ? appViewModel.scheduledPlaybackServerName + " · " + appViewModel.scheduledPlaybackMediaName
                                        : appViewModel.scheduledPlaybackServerName
                                visible: text.length > 0
                                elide: Text.ElideRight
                            }
                        }

                        ModernButton {
                            text: t("action.stop")
                            danger: true
                            visible: appViewModel.scheduledPlaybackActive || appViewModel.scheduledPlaybackWaiting
                            onClicked: appViewModel.stopScheduledPlayback()
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        visible: appViewModel.scheduledPlaybackTargetSeconds > 0

                        RowLayout {
                            Layout.fillWidth: true
                            MutedText { text: t("schedule.progress") }
                            Item { Layout.fillWidth: true }
                            MutedText {
                                text: appViewModel.formatDuration(appViewModel.scheduledPlaybackElapsedSeconds)
                                    + " / " + appViewModel.formatDuration(appViewModel.scheduledPlaybackTargetSeconds)
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 6
                            radius: 3
                            color: theme.border

                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                radius: 3
                                color: scheduledTasksFlick.statusColor()
                                width: parent.width * Math.min(1, appViewModel.scheduledPlaybackElapsedSeconds
                                    / Math.max(1, appViewModel.scheduledPlaybackTargetSeconds))
                            }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                SectionHeader {
                    Layout.fillWidth: true
                    title: t("nav.scheduledTasks")
                    subtitle: appViewModel.scheduledPlaybackTasks.count + " " + t("schedule.savedConfigs")
                }

                ModernButton {
                    text: t("schedule.add")
                    enabled: appViewModel.scheduledEmbySources.count > 0
                    onClicked: {
                        appViewModel.beginAddScheduledPlaybackTask()
                        scheduledTaskEditorDialog.editing = false
                        scheduledTaskEditorDialog.open()
                    }
                }
            }

            ListView {
                id: scheduledTaskList
                Layout.fillWidth: true
                Layout.preferredHeight: count > 0 ? count * 140 : 0
                visible: count > 0
                interactive: false
                spacing: 10
                model: appViewModel.scheduledPlaybackTasks

                delegate: Rectangle {
                    width: scheduledTaskList.width
                    height: 130
                    radius: 8
                    color: taskMouse.hovered ? theme.elevatedHover : theme.surface
                    border.color: theme.border

                    HoverHandler { id: taskMouse }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 16

                        Rectangle {
                            Layout.preferredWidth: 4
                            Layout.fillHeight: true
                            radius: 2
                            color: model.scheduleType === "manual" || model.enabled ? theme.primary : theme.subtle
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 5

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    text: model.serverName
                                    color: theme.text
                                    font.pixelSize: 17
                                    font.bold: true
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    visible: model.privateMode
                                    Layout.preferredHeight: 24
                                    Layout.minimumWidth: 76
                                    Layout.maximumWidth: 112
                                    radius: 8
                                    color: theme.primary
                                    border.color: theme.primary

                                    Label {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        text: t("history.privateBadge")
                                        color: "#ffffff"
                                        font.pixelSize: 11
                                        font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideRight
                                    }
                                }

                                Rectangle {
                                    visible: model.scheduleType !== "manual"
                                    Layout.preferredHeight: 24
                                    Layout.minimumWidth: 68
                                    Layout.maximumWidth: 104
                                    radius: 8
                                    color: model.enabled ? root.withAlpha(theme.success, 0.16) : theme.elevated
                                    border.color: model.enabled ? root.withAlpha(theme.success, 0.62) : theme.border

                                    Label {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        text: model.enabled ? t("schedule.enabledBadge") : t("schedule.disabledBadge")
                                        color: model.enabled ? theme.success : theme.muted
                                        font.pixelSize: 11
                                        font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideRight
                                    }
                                }
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: model.username + " · "
                                    + appViewModel.formatScheduledPlaybackSchedule(
                                        model.scheduleType, model.startTime, model.scheduleDays)
                                elide: Text.ElideRight
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: t("schedule.duration") + " · "
                                    + appViewModel.formatDuration(model.durationMinutes * 60)
                                elide: Text.ElideRight
                            }
                        }

                        ModernButton {
                            text: t("schedule.runNow")
                            enabled: !appViewModel.scheduledPlaybackActive && !appViewModel.scheduledPlaybackWaiting
                            onClicked: appViewModel.runScheduledPlaybackTaskNow(index)
                        }

                        ModernButton {
                            text: t("action.edit")
                            onClicked: {
                                appViewModel.editScheduledPlaybackTask(index)
                                scheduledTaskEditorDialog.editing = true
                                scheduledTaskEditorDialog.open()
                            }
                        }

                        ModernButton {
                            text: t("action.delete")
                            danger: true
                            onClicked: {
                                root.pendingScheduledDeleteRow = index
                                scheduledTaskDeleteDialog.open()
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                visible: appViewModel.scheduledPlaybackTasks.count === 0
                radius: 8
                color: theme.surface
                border.color: theme.border

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 460)
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: appViewModel.scheduledEmbySources.count > 0 ? t("schedule.empty") : t("schedule.noSources")
                        color: theme.text
                        font.pixelSize: 17
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }

    component EncryptedHlsRestorePage: Flickable {
        id: restorePage
        readonly property var vm: appViewModel.encryptedHlsRestore
        readonly property color accentColor: root.serviceAccentColor("Restore")
        contentWidth: width
        contentHeight: restoreColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: restoreColumn
            width: restorePage.width
            spacing: 18

            Rectangle {
                id: restoreControls
                Layout.fillWidth: true
                Layout.preferredHeight: restoreControlsContent.implicitHeight + 36
                radius: 8
                color: theme.surface
                border.color: restorePage.vm.running ? restorePage.accentColor : theme.border

                ColumnLayout {
                    id: restoreControlsContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 18
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14
                        ServiceTypeIcon {
                            serviceType: "Restore"
                            Layout.preferredWidth: 52
                            Layout.preferredHeight: 52
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label {
                                Layout.fillWidth: true
                                text: t("restore.heroTitle")
                                color: theme.text
                                font.pixelSize: 19
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            MutedText {
                                Layout.fillWidth: true
                                text: t("restore.heroSubtitle")
                                wrapMode: Text.WordWrap
                            }
                        }
                        ServiceStatusChip {
                            text: appViewModel.ffmpegCapabilityState === "probing" ? t("m3u8s.ffmpegProbing")
                                : appViewModel.m3u8sFfmpegAvailable ? t("m3u8s.ffmpegReady")
                                : appViewModel.ffmpegCapabilityState === "incompatible" ? t("m3u8s.ffmpegIncompatible") : t("m3u8s.ffmpegMissing")
                            accentColor: appViewModel.ffmpegCapabilityState === "probing" ? theme.muted
                                : appViewModel.m3u8sFfmpegAvailable ? theme.success : theme.danger
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        ModernButton {
                            text: t("restore.addFiles")
                            enabled: !restorePage.vm.running
                            onClicked: restorePage.vm.chooseSources()
                        }
                        ModernButton {
                            text: t("m3u8s.importTssl")
                            enabled: !restorePage.vm.running
                            onClicked: appViewModel.restoreManagedTssl()
                        }
                        ModernButton {
                            text: t("m3u8s.chooseFfmpeg")
                            enabled: !restorePage.vm.running && !appViewModel.m3u8sPackaging
                            onClicked: appViewModel.chooseFfmpegExecutable()
                        }
                        Item { Layout.fillWidth: true }
                    }

                    MutedText {
                        Layout.fillWidth: true
                        text: t("restore.keysHint")
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                    }

                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.border }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: restorePage.width >= 820 ? 2 : 1
                        columnSpacing: 24
                        rowSpacing: 14
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 560
                            Layout.alignment: Qt.AlignTop
                            spacing: 8
                            Label { text: t("restore.output"); color: theme.text; font.pixelSize: 13; font.bold: true }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 36
                                    color: theme.elevated
                                    border.color: theme.border
                                    radius: 8
                                    Label {
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        text: restorePage.vm.outputDirectory || t("restore.chooseOutputHint")
                                        color: restorePage.vm.outputDirectory.length > 0 ? theme.text : theme.muted
                                        font.pixelSize: 12
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideMiddle
                                    }
                                }
                                ModernButton {
                                    text: t("restore.chooseOutput")
                                    enabled: !restorePage.vm.running
                                    onClicked: restorePage.vm.chooseOutputDirectory()
                                }
                            }
                            MutedText {
                                Layout.fillWidth: true
                                text: t("restore.safeOutput")
                                wrapMode: Text.WordWrap
                                font.pixelSize: 11
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 340
                            Layout.alignment: Qt.AlignTop
                            spacing: 8
                            Label { text: t("restore.format"); color: theme.text; font.pixelSize: 13; font.bold: true }
                            ModernComboBox {
                                Layout.fillWidth: true
                                enabled: !restorePage.vm.running
                                textRole: "label"
                                valueRole: "value"
                                model: [
                                    { label: t("restore.original"), value: "original" },
                                    { label: "MKV", value: "mkv" },
                                    { label: "MP4", value: "mp4" }
                                ]
                                currentIndex: restorePage.vm.format === "mkv" ? 1 : restorePage.vm.format === "mp4" ? 2 : 0
                                onActivated: restorePage.vm.format = model[index].value
                            }
                            MutedText {
                                Layout.fillWidth: true
                                text: t("restore.formatHint")
                                wrapMode: Text.WordWrap
                                font.pixelSize: 11
                            }
                        }
                    }

                    MutedText {
                        Layout.fillWidth: true
                        text: t("restore.note")
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        ModernButton {
                            text: t("restore.start")
                            enabled: !restorePage.vm.running && restorePage.vm.count > 0
                                && restorePage.vm.outputDirectory.length > 0 && appViewModel.m3u8sFfmpegAvailable
                            onClicked: restorePage.vm.start()
                            background: Rectangle {
                                radius: 8
                                color: parent.enabled ? (parent.hovered ? Qt.lighter(restorePage.accentColor, 1.10)
                                    : restorePage.accentColor) : theme.elevated
                            }
                            contentItem: Label {
                                text: parent.text
                                color: parent.enabled ? "#ffffff" : theme.subtle
                                font: parent.font
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                        ModernButton {
                            visible: restorePage.vm.running
                            text: t("restore.cancel")
                            enabled: restorePage.vm.phase !== "canceling"
                            onClicked: restorePage.vm.cancel()
                        }
                        Item { Layout.fillWidth: true }
                        ModernButton {
                            text: t("m3u8s.openOutput")
                            enabled: restorePage.vm.outputDirectory.length > 0
                            onClicked: restorePage.vm.openOutputDirectory()
                        }
                    }

                    ColumnLayout {
                        visible: restorePage.vm.running
                        Layout.fillWidth: true
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            MutedText { text: t("restore.phase." + restorePage.vm.phase); Layout.fillWidth: true }
                            Label {
                                text: Math.round(restorePage.vm.progress * 100) + "%"
                                color: restorePage.accentColor
                                font.pixelSize: 12
                                font.bold: true
                            }
                        }
                        ProgressBar { Layout.fillWidth: true; from: 0; to: 1; value: restorePage.vm.progress }
                    }
                    Label {
                        visible: restorePage.vm.error.length > 0
                        Layout.fillWidth: true
                        text: restorePage.vm.error
                        color: theme.danger
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(300, restorePage.height - restoreControls.height - 18)
                radius: 8
                color: theme.surface
                border.color: theme.border

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: t("restore.queue"); color: theme.text; font.pixelSize: 16; font.bold: true }
                        ServiceStatusChip { text: t("restore.queueCount").arg(restorePage.vm.count); accentColor: restorePage.accentColor }
                        Item { Layout.fillWidth: true }
                        ModernButton {
                            text: t("restore.clear")
                            enabled: restorePage.vm.count > 0 && !restorePage.vm.running
                            onClicked: restorePage.vm.clear()
                        }
                    }
                    MutedText {
                        visible: restorePage.vm.successCount + restorePage.vm.failureCount > 0 || restorePage.vm.phase === "canceled"
                        Layout.fillWidth: true
                        text: (restorePage.vm.phase === "canceled" ? t("restore.phase.canceled") + " · " : "")
                            + t("restore.summary").arg(restorePage.vm.successCount).arg(restorePage.vm.failureCount)
                        font.pixelSize: 12
                    }
                    Item {
                        visible: restorePage.vm.count === 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 24, 580)
                            spacing: 12
                            ServiceTypeIcon { serviceType: "Restore"; Layout.alignment: Qt.AlignHCenter; opacity: 0.72 }
                            Label {
                                Layout.fillWidth: true
                                text: t("restore.emptyTitle")
                                color: theme.text
                                font.pixelSize: 16
                                font.bold: true
                                horizontalAlignment: Text.AlignHCenter
                            }
                            MutedText {
                                Layout.fillWidth: true
                                text: t("restore.emptyHint")
                                wrapMode: Text.WordWrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }
                    }
                    ListView {
                        id: restoreQueue
                        visible: restorePage.vm.count > 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 8
                        boundsBehavior: Flickable.StopAtBounds
                        model: restorePage.vm.items
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            id: restoreRow
                            required property int index
                            required property string fileName
                            required property string sourcePath
                            required property string itemState
                            required property string outputPath
                            required property string itemError
                            required property bool legacyName
                            readonly property color stateColor: itemState === "failed" ? theme.danger
                                : itemState === "completed" ? theme.success
                                : itemState === "restoring" || itemState === "preparing" ? restorePage.accentColor : theme.muted
                            width: restoreQueue.width
                            height: restoreRowContent.implicitHeight + 24
                            radius: 8
                            color: theme.elevated
                            border.color: itemState === "restoring" || itemState === "preparing"
                                ? root.withAlpha(restorePage.accentColor, 0.65) : theme.border
                            ColumnLayout {
                                id: restoreRowContent
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 12
                                spacing: 6
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: restoreRow.fileName
                                        color: theme.text
                                        font.pixelSize: 13
                                        font.bold: true
                                        elide: Text.ElideMiddle
                                    }
                                    ServiceStatusChip { text: t("restore.phase." + restoreRow.itemState); accentColor: restoreRow.stateColor }
                                    IconButton {
                                        text: "×"
                                        visible: !restorePage.vm.running
                                        implicitWidth: 28
                                        implicitHeight: 28
                                        onClicked: restorePage.vm.remove(restoreRow.index)
                                        Accessible.name: t("action.remove")
                                    }
                                }
                                MutedText {
                                    Layout.fillWidth: true
                                    text: restoreRow.outputPath || restoreRow.sourcePath
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 11
                                }
                                Label {
                                    visible: restoreRow.itemError.length > 0
                                    Layout.fillWidth: true
                                    text: restoreRow.itemError
                                    color: theme.danger
                                    font.pixelSize: 12
                                    wrapMode: Text.WordWrap
                                }
                                MutedText {
                                    visible: restoreRow.legacyName && restorePage.vm.format === "original"
                                    Layout.fillWidth: true
                                    text: t("restore.legacy")
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    component M3u8sManagerPage: Flickable {
        id: m3u8sFlick
        readonly property color accentColor: root.serviceAccentColor("M3u8s")
        contentWidth: width
        contentHeight: m3u8sColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        function phaseText(phase) {
            var key = "m3u8s.phase." + phase
            var translated = t(key)
            return translated === key ? t("m3u8s.processingStatus") : translated
        }

        ColumnLayout {
            id: m3u8sColumn
            width: m3u8sFlick.width
            spacing: 18

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: packageCreatorContent.implicitHeight + 34
                radius: 8
                color: theme.surface
                border.color: appViewModel.m3u8sPackaging
                    ? root.withAlpha(m3u8sFlick.accentColor, 0.82) : theme.border

                ColumnLayout {
                    id: packageCreatorContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 17
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        ServiceTypeIcon {
                            Layout.preferredWidth: 52
                            Layout.preferredHeight: 52
                            Layout.alignment: Qt.AlignTop
                            serviceType: "M3u8s"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                text: t("m3u8s.createTitle")
                                color: theme.text
                                font.pixelSize: 19
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: t("m3u8s.createSubtitle")
                                wrapMode: Text.WordWrap
                            }
                        }

                        Rectangle {
                            id: ffmpegStatusChip
                            Layout.preferredWidth: ffmpegStatusLabel.implicitWidth + 26
                            Layout.preferredHeight: 30
                            radius: 8
                            // While a (re-)probe runs the answer is unknown, not negative,
                            // so the chip must not wear the error colour.
                            readonly property bool probing:
                                appViewModel.ffmpegCapabilityState === "probing"
                            readonly property color stateColor: probing
                                ? theme.muted
                                : (appViewModel.m3u8sFfmpegAvailable ? theme.success : theme.danger)
                            color: root.withAlpha(stateColor, darkTheme ? 0.16 : 0.09)
                            border.color: root.withAlpha(stateColor, 0.52)

                            Label {
                                id: ffmpegStatusLabel
                                anchors.centerIn: parent
                                text: appViewModel.ffmpegCapabilityState === "probing"
                                    ? t("m3u8s.ffmpegProbing")
                                    : appViewModel.m3u8sFfmpegAvailable
                                        ? t("m3u8s.ffmpegReady")
                                        : appViewModel.ffmpegCapabilityState === "incompatible"
                                            ? t("m3u8s.ffmpegIncompatible")
                                            : t("m3u8s.ffmpegMissing")
                                color: ffmpegStatusChip.stateColor
                                font.pixelSize: 11
                                font.bold: true
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            Layout.preferredWidth: 112
                            text: t("m3u8s.ffmpegPath")
                            color: theme.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: 38
                            radius: 8
                            color: theme.input
                            border.color: theme.border
                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                text: appViewModel.m3u8sFfmpegPath.length > 0
                                    ? appViewModel.m3u8sFfmpegPath
                                    : t("m3u8s.ffmpegPathAuto")
                                color: appViewModel.m3u8sFfmpegPath.length > 0
                                    ? theme.text : theme.muted
                                font.pixelSize: 13
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideMiddle
                            }
                        }

                        ModernButton {
                            enabled: !appViewModel.m3u8sPackaging
                            text: t("m3u8s.chooseFfmpeg")
                            onClicked: appViewModel.chooseFfmpegExecutable()
                        }

                        ModernButton {
                            enabled: !appViewModel.m3u8sPackaging
                                && appViewModel.m3u8sFfmpegPath.length > 0
                            text: t("m3u8s.ffmpegPathClear")
                            onClicked: appViewModel.clearFfmpegExecutablePath()
                        }

                        ModernButton {
                            enabled: !appViewModel.m3u8sPackaging
                                && appViewModel.ffmpegCapabilityState !== "probing"
                            text: t("m3u8s.ffmpegReprobe")
                            onClicked: appViewModel.reprobeFfmpeg()
                        }
                    }

                    // Shows the binary that is really in use, so an override that
                    // went stale (moved or deleted) is visible instead of silent.
                    MutedText {
                        Layout.fillWidth: true
                        visible: appViewModel.ffmpegCapabilityState !== "probing"
                        text: appViewModel.ffmpegEffectivePath.length === 0
                            ? t("m3u8s.ffmpegPathNone")
                            : appViewModel.ffmpegCapabilityState !== "available"
                                // Not usable: naming it "in use" would contradict the chip.
                                ? t("m3u8s.ffmpegPathLast").arg(appViewModel.ffmpegEffectivePath)
                                : (appViewModel.m3u8sFfmpegPath.length > 0
                                        && appViewModel.ffmpegEffectivePath !== appViewModel.m3u8sFfmpegPath)
                                    ? t("m3u8s.ffmpegPathIgnored").arg(appViewModel.ffmpegEffectivePath)
                                    : t("m3u8s.ffmpegPathEffective").arg(appViewModel.ffmpegEffectivePath)
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            Layout.preferredWidth: 112
                            text: t("m3u8s.parallelJobs")
                            color: theme.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        ModernSpinBox {
                            from: 1
                            to: appViewModel.m3u8sMaximumParallelJobs
                            stepSize: 1
                            value: appViewModel.m3u8sParallelJobs
                            enabled: !appViewModel.m3u8sPackaging
                            onValueModified: appViewModel.m3u8sParallelJobs = value
                            textFromValue: function(value, locale) {
                                return t("m3u8s.jobs").arg(value)
                            }
                            valueFromText: function(text, locale) {
                                var parsed = parseInt(text)
                                return isNaN(parsed) ? appViewModel.m3u8sParallelJobs : parsed
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            Layout.preferredWidth: 112
                            text: t("m3u8s.outputTarget")
                            color: theme.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        ModernComboBox {
                            Layout.preferredWidth: 190
                            enabled: !appViewModel.m3u8sPackaging
                            textRole: "label"
                            valueRole: "value"
                            model: [
                                { label: t("m3u8s.outputLocal"), value: "local" },
                                { label: t("m3u8s.outputWebDav"), value: "webdav" }
                            ]
                            currentIndex: appViewModel.m3u8sOutputMode === "webdav" ? 1 : 0
                            onActivated: appViewModel.m3u8sOutputMode = model[index].value
                        }

                        Item { Layout.fillWidth: true }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            Layout.preferredWidth: 112
                            text: t("m3u8s.outputDirectory")
                            color: theme.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: 38
                            radius: 8
                            color: theme.input
                            border.color: theme.border

                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                text: appViewModel.m3u8sOutputMode === "webdav"
                                    ? appViewModel.m3u8sWebDavPath
                                    : appViewModel.m3u8sOutputDirectory
                                color: theme.text
                                font.pixelSize: 13
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideMiddle
                            }
                        }

                        ModernButton {
                            enabled: !appViewModel.m3u8sPackaging
                            text: appViewModel.m3u8sOutputMode === "webdav"
                                ? t("m3u8s.chooseRemoteFolder") : t("m3u8s.chooseFolder")
                            onClicked: appViewModel.m3u8sOutputMode === "webdav"
                                ? m3u8sWebDavDialog.open() : appViewModel.chooseM3u8sOutputDirectory()
                        }

                        ModernButton {
                            enabled: appViewModel.m3u8sOutputMode === "local"
                                && appViewModel.m3u8sOutputDirectory.length > 0
                            text: t("m3u8s.openOutput")
                            onClicked: appViewModel.openM3u8sConfiguredOutputDirectory()
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: appViewModel.m3u8sOutputMode === "webdav"

                        Label {
                            Layout.preferredWidth: 112
                            text: t("m3u8s.fallbackDirectory")
                            color: theme.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: 38
                            radius: 8
                            color: theme.input
                            border.color: theme.border
                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                text: appViewModel.m3u8sFallbackDirectory
                                color: theme.text
                                font.pixelSize: 13
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideMiddle
                            }
                        }

                        ModernButton {
                            enabled: !appViewModel.m3u8sPackaging
                            text: t("m3u8s.chooseFallback")
                            onClicked: appViewModel.chooseM3u8sFallbackDirectory()
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: appViewModel.m3u8sOutputMode === "webdav"

                        Label {
                            Layout.preferredWidth: 112
                            text: t("m3u8s.temporaryDirectory")
                            color: theme.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: 38
                            radius: 8
                            color: theme.input
                            border.color: theme.border
                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                text: appViewModel.m3u8sTemporaryDirectory.length > 0
                                    ? appViewModel.m3u8sTemporaryDirectory
                                    : t("m3u8s.temporaryDirectoryUnset")
                                color: appViewModel.m3u8sTemporaryDirectory.length > 0
                                    ? theme.text : theme.muted
                                font.pixelSize: 13
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideMiddle
                            }
                        }

                        ModernButton {
                            enabled: !appViewModel.m3u8sPackaging
                            text: t("m3u8s.chooseTemporary")
                            onClicked: appViewModel.chooseM3u8sTemporaryDirectory()
                        }
                    }

                    ModernCheckBox {
                        visible: appViewModel.m3u8sOutputMode === "webdav"
                        enabled: !appViewModel.m3u8sPackaging
                        text: t("m3u8s.keepSuccessfulLocal")
                        checked: appViewModel.m3u8sKeepSuccessfulLocal
                        onToggled: appViewModel.m3u8sKeepSuccessfulLocal = checked
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: bindingOptimizer.calculateColumns(width, [
                            {width: 760, columns: 1},
                            {width: 9999, columns: 4}
                        ])
                        columnSpacing: 12
                        rowSpacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            spacing: 6

                            Label {
                                text: t("m3u8s.videoEncoding")
                                color: theme.text
                                font.pixelSize: 12
                                font.bold: true
                            }

                            ModernComboBox {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                enabled: !appViewModel.m3u8sPackaging
                                textRole: "label"
                                valueRole: "value"
                                model: [
                                    { label: t("m3u8s.encodingCopy"), value: "copy" },
                                    { label: t("m3u8s.encodingH264"), value: "h264" },
                                    { label: t("m3u8s.encodingH265"), value: "h265" },
                                    { label: t("m3u8s.encodingAuto"), value: "auto" }
                                ]
                                currentIndex: appViewModel.m3u8sVideoEncoding === "copy" ? 0
                                    : appViewModel.m3u8sVideoEncoding === "h265" ? 2
                                    : appViewModel.m3u8sVideoEncoding === "auto" ? 3 : 1
                                onActivated: appViewModel.m3u8sVideoEncoding = model[index].value
                            }

                            Label {
                                visible: appViewModel.m3u8sVideoEncoding === "auto"
                                text: t("m3u8s.autoCopyCodecs")
                                color: theme.muted
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                            }

                            RowLayout {
                                visible: appViewModel.m3u8sVideoEncoding === "auto"
                                Layout.fillWidth: true
                                spacing: 8

                                ModernCheckBox {
                                    text: t("m3u8s.autoCodecH264")
                                    enabled: appViewModel.m3u8sAutoVideoCodecs.length > 1
                                    checked: appViewModel.m3u8sAutoVideoCodecs.indexOf("h264") >= 0
                                    onToggled: {
                                        var codecs = appViewModel.m3u8sAutoVideoCodecs.slice()
                                        var position = codecs.indexOf("h264")
                                        if (checked && position < 0) codecs.push("h264")
                                        else if (!checked && position >= 0) codecs.splice(position, 1)
                                        appViewModel.m3u8sAutoVideoCodecs = codecs
                                    }
                                }

                                ModernCheckBox {
                                    text: t("m3u8s.autoCodecH265")
                                    enabled: appViewModel.m3u8sAutoVideoCodecs.length > 1
                                    checked: appViewModel.m3u8sAutoVideoCodecs.indexOf("h265") >= 0
                                    onToggled: {
                                        var codecs = appViewModel.m3u8sAutoVideoCodecs.slice()
                                        var position = codecs.indexOf("h265")
                                        if (checked && position < 0) codecs.push("h265")
                                        else if (!checked && position >= 0) codecs.splice(position, 1)
                                        appViewModel.m3u8sAutoVideoCodecs = codecs
                                    }
                                }
                            }

                            Label {
                                visible: appViewModel.m3u8sVideoEncoding === "auto"
                                text: t("m3u8s.autoTarget")
                                color: theme.muted
                                font.pixelSize: 11
                            }

                            ModernComboBox {
                                visible: appViewModel.m3u8sVideoEncoding === "auto"
                                Layout.fillWidth: true
                                enabled: !appViewModel.m3u8sPackaging
                                textRole: "label"
                                valueRole: "value"
                                model: [
                                    { label: t("m3u8s.encodingH264"), value: "h264" },
                                    { label: t("m3u8s.encodingH265"), value: "h265" }
                                ]
                                currentIndex: appViewModel.m3u8sAutoVideoTarget === "h265" ? 1 : 0
                                onActivated: appViewModel.m3u8sAutoVideoTarget = model[index].value
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            spacing: 6

                            Label {
                                text: t("m3u8s.audioEncoding")
                                color: theme.text
                                font.pixelSize: 12
                                font.bold: true
                            }

                            ModernComboBox {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                enabled: !appViewModel.m3u8sPackaging
                                textRole: "label"
                                valueRole: "value"
                                model: [
                                    { label: t("m3u8s.encodingCopy"), value: "copy" },
                                    { label: t("m3u8s.audioAac"), value: "aac" }
                                ]
                                currentIndex: appViewModel.m3u8sAudioEncoding === "copy" ? 0 : 1
                                onActivated: appViewModel.m3u8sAudioEncoding = model[index].value
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            spacing: 6

                            Label {
                                text: t("m3u8s.videoQuality")
                                color: theme.text
                                font.pixelSize: 12
                                font.bold: true
                            }

                            ModernComboBox {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                enabled: !appViewModel.m3u8sPackaging
                                    && appViewModel.m3u8sVideoEncoding !== "copy"
                                opacity: enabled ? 1.0 : 0.5
                                textRole: "label"
                                valueRole: "value"
                                model: [
                                    { label: t("m3u8s.qualityHigh"), value: "high" },
                                    { label: t("m3u8s.qualityBalanced"), value: "balanced" },
                                    { label: t("m3u8s.qualityCompact"), value: "compact" }
                                ]
                                currentIndex: appViewModel.m3u8sVideoQuality === "high" ? 0
                                    : appViewModel.m3u8sVideoQuality === "compact" ? 2 : 1
                                onActivated: appViewModel.m3u8sVideoQuality = model[index].value
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            spacing: 6

                            Label {
                                text: t("m3u8s.containerFormat")
                                color: theme.text
                                font.pixelSize: 12
                                font.bold: true
                            }

                            ModernComboBox {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                enabled: !appViewModel.m3u8sPackaging
                                textRole: "label"
                                valueRole: "value"
                                model: [
                                    { label: t("m3u8s.formatM3u8s"), value: "m3u8s" },
                                    { label: t("m3u8s.formatM3u8sp"), value: "m3u8sp" }
                                ]
                                currentIndex: appViewModel.m3u8sContainerFormat === "m3u8s" ? 0 : 1
                                onActivated: appViewModel.m3u8sContainerFormat = model[index].value
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            text: t("m3u8s.segmentDuration")
                            color: theme.text
                            font.pixelSize: 13
                            font.bold: true
                        }

                        ModernSpinBox {
                            from: 2
                            to: 30
                            stepSize: 1
                            value: appViewModel.m3u8sSegmentDuration
                            enabled: !appViewModel.m3u8sPackaging
                            onValueModified: appViewModel.m3u8sSegmentDuration = value
                            textFromValue: function(value, locale) {
                                return t("m3u8s.seconds").arg(value)
                            }
                            valueFromText: function(text, locale) {
                                var parsed = parseInt(text)
                                return isNaN(parsed) ? appViewModel.m3u8sSegmentDuration : parsed
                            }
                        }

                        Item { Layout.fillWidth: true }

                        ModernButton {
                            visible: appViewModel.m3u8sPackaging
                            text: t("action.cancel")
                            danger: true
                            onClicked: appViewModel.cancelM3u8sPackaging()
                        }

                        ModernButton {
                            visible: !appViewModel.m3u8sPackaging
                            enabled: appViewModel.m3u8sFfmpegAvailable
                                && (appViewModel.m3u8sOutputMode === "local"
                                    ? appViewModel.m3u8sOutputDirectory.length > 0
                                    : appViewModel.m3u8sWebDavPath.length > 0
                                        && appViewModel.m3u8sTemporaryDirectory.length > 0
                                        && appViewModel.m3u8sFallbackDirectory.length > 0)
                            text: t("m3u8s.createAction")
                            accent: true
                            onClicked: {
                                appViewModel.clearM3u8sSources()
                                m3u8sSourceDialog.open()
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: appViewModel.m3u8sPackaging
                        spacing: 7

                        RowLayout {
                            Layout.fillWidth: true

                            Label {
                                Layout.fillWidth: true
                                text: m3u8sFlick.phaseText(appViewModel.m3u8sPackagingPhase)
                                color: m3u8sFlick.accentColor
                                font.pixelSize: 12
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            Label {
                                text: Math.round(appViewModel.m3u8sPackagingProgress * 100) + "%"
                                color: theme.text
                                font.pixelSize: 12
                                font.bold: true
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 7
                            radius: 3
                            color: theme.input
                            clip: true

                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(1, appViewModel.m3u8sPackagingProgress))
                                height: parent.height
                                radius: parent.radius
                                color: m3u8sFlick.accentColor

                                Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: appViewModel.m3u8sOutputMode === "webdav"
                                && (appViewModel.m3u8sUploading || appViewModel.m3u8sUploadProgress > 0)

                            Label {
                                Layout.fillWidth: true
                                text: t("m3u8s.uploadProgress")
                                color: theme.text
                                font.pixelSize: 12
                            }
                            Label {
                                text: Math.round(appViewModel.m3u8sUploadProgress * 100) + "%"
                                color: theme.text
                                font.pixelSize: 12
                                font.bold: true
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 7
                            visible: appViewModel.m3u8sOutputMode === "webdav"
                                && (appViewModel.m3u8sUploading || appViewModel.m3u8sUploadProgress > 0)
                            radius: 3
                            color: theme.input
                            clip: true
                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(1, appViewModel.m3u8sUploadProgress))
                                height: parent.height
                                radius: parent.radius
                                color: theme.success
                                Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                            }
                        }
                    }

                    MutedText {
                        Layout.fillWidth: true
                        visible: appViewModel.m3u8sStatus.length > 0
                        text: appViewModel.m3u8sStatus
                        color: appViewModel.m3u8sPackaging ? theme.muted : m3u8sFlick.accentColor
                        wrapMode: Text.WordWrap
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SectionHeader {
                    Layout.fillWidth: true
                    title: t("m3u8s.savedTitle")
                    subtitle: t("m3u8s.savedSubtitle")
                }

                ModernButton {
                    text: t("action.refresh")
                    onClicked: {
                        root.clearTsslBatchSelection()
                        appViewModel.refreshTsslPackages()
                    }
                }

                ModernButton {
                    text: t("m3u8s.openStorage")
                    onClicked: appViewModel.openTsslStorageDirectory()
                }

                ModernButton {
                    text: t("m3u8s.importTssl")
                    enabled: !appViewModel.m3u8sBatchExporting
                    onClicked: appViewModel.restoreManagedTssl()
                }

                ModernButton {
                    text: t("m3u8s.batchManage")
                    enabled: appViewModel.tsslPackages.totalCount > 0
                        && !appViewModel.m3u8sBatchExporting
                    onClicked: tsslBatchManageDialog.open()
                }

                LoadingSpinner {
                    visible: appViewModel.m3u8sBatchExporting
                    running: visible
                    implicitWidth: 22
                    implicitHeight: 22
                }

            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: appViewModel.tsslPackages.count > 0

                Repeater {
                    model: appViewModel.tsslPackages

                    delegate: Rectangle {
                        id: tsslRow
                        required property int index
                        required property string rootDigest
                        required property string identifierPreview
                        required property int identifierLength
                        required property var modifiedAt
                        required property real fileSize
                        required property int manifestCount
                        required property int segmentCount
                        required property int resourceCount
                        required property bool validPackage
                        required property string validationError

                        Layout.fillWidth: true
                        Layout.preferredHeight: 122
                        radius: 8
                        color: tsslMouse.containsMouse ? theme.elevatedHover : theme.elevated
                        border.color: !tsslRow.validPackage ? root.withAlpha(theme.danger, 0.66)
                            : tsslMouse.containsMouse
                            ? root.withAlpha(m3u8sFlick.accentColor, 0.72) : theme.border
                        opacity: tsslRow.validPackage ? 1.0 : 0.82

                        MouseArea {
                            id: tsslMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 15
                            spacing: 14

                            ServiceTypeIcon {
                                Layout.preferredWidth: 48
                                Layout.preferredHeight: 48
                                Layout.alignment: Qt.AlignTop
                                serviceType: "M3u8s"
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                spacing: 5

                                RowLayout {
                                    Layout.fillWidth: true

                                    Label {
                                        Layout.fillWidth: true
                                        text: tsslRow.validPackage
                                            ? t("m3u8s.identifier") + "  " + tsslRow.identifierPreview
                                            : t("m3u8s.invalidSavedPackage")
                                        color: theme.text
                                        font.pixelSize: 14
                                        font.bold: true
                                        font.family: tsslRow.validPackage ? "monospace" : root.font.family
                                        elide: Text.ElideMiddle
                                    }

                                    Rectangle {
                                        visible: tsslRow.validPackage
                                        Layout.preferredWidth: identifierLengthLabel.implicitWidth + 18
                                        Layout.preferredHeight: 23
                                        radius: 7
                                        color: root.withAlpha(m3u8sFlick.accentColor, darkTheme ? 0.18 : 0.10)
                                        border.color: root.withAlpha(m3u8sFlick.accentColor, 0.48)

                                        Label {
                                            id: identifierLengthLabel
                                            anchors.centerIn: parent
                                            text: t("m3u8s.identifierLength").arg(tsslRow.identifierLength)
                                            color: m3u8sFlick.accentColor
                                            font.pixelSize: 10
                                            font.bold: true
                                        }
                                    }
                                }

                                MutedText {
                                    Layout.fillWidth: true
                                    text: "SHA-256  " + tsslRow.rootDigest
                                    font.family: "monospace"
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 14

                                    Label {
                                        Layout.fillWidth: !tsslRow.validPackage
                                        text: tsslRow.validPackage
                                            ? t("m3u8s.segments").arg(tsslRow.segmentCount)
                                            : tsslRow.validationError
                                        color: tsslRow.validPackage ? theme.muted : theme.danger
                                        font.pixelSize: 12
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }

                                    MutedText {
                                        text: root.formatBytes(tsslRow.fileSize)
                                        font.pixelSize: 12
                                    }

                                    MutedText {
                                        text: Qt.formatDateTime(tsslRow.modifiedAt, "yyyy-MM-dd  HH:mm")
                                        font.pixelSize: 12
                                    }

                                    Item { Layout.fillWidth: true }
                                }
                            }

                            ColumnLayout {
                                Layout.preferredWidth: 108
                                Layout.fillHeight: true
                                spacing: 8

                                ModernButton {
                                    Layout.fillWidth: true
                                    text: t("m3u8s.exportTssl")
                                    enabled: tsslRow.validPackage && !appViewModel.m3u8sBatchExporting
                                    onClicked: appViewModel.exportManagedTssl(tsslRow.index)
                                }

                                ModernButton {
                                    Layout.fillWidth: true
                                    text: t("action.delete")
                                    danger: true
                                    enabled: !appViewModel.m3u8sBatchExporting
                                    onClicked: {
                                        root.pendingTsslDeleteDigest = tsslRow.rootDigest
                                        tsslDeleteDialog.open()
                                    }
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    spacing: 10
                    visible: appViewModel.tsslPackagesHasMore

                    LoadingSpinner {
                        visible: appViewModel.tsslPackagesLoading
                        running: visible
                        implicitWidth: 18
                        implicitHeight: 18
                    }

                    ModernButton {
                        text: t("m3u8s.loadMore")
                        enabled: !appViewModel.tsslPackagesLoading
                        onClicked: appViewModel.loadMoreTsslPackages()
                    }
                }
            }

            PageLoadingPanel {
                Layout.alignment: Qt.AlignHCenter
                visible: appViewModel.tsslPackagesLoading && appViewModel.tsslPackages.count === 0
                title: t("m3u8s.loading")
                subtitle: t("m3u8s.loadingHint")
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 170
                visible: !appViewModel.tsslPackagesLoading && appViewModel.tsslPackages.count === 0
                radius: 8
                color: theme.surface
                border.color: theme.border

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 460)
                    spacing: 9

                    ServiceTypeIcon {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 50
                        Layout.preferredHeight: 50
                        serviceType: "M3u8s"
                    }

                    Label {
                        Layout.fillWidth: true
                        text: appViewModel.tsslPackages.totalCount > 0
                            ? t("m3u8s.noDateResults") : t("m3u8s.noPackages")
                        color: theme.text
                        font.pixelSize: 17
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                    }

                    MutedText {
                        Layout.fillWidth: true
                        text: appViewModel.tsslPackages.totalCount > 0
                            ? t("m3u8s.filterDate") : t("m3u8s.noPackagesHint")
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Item { Layout.preferredHeight: 8 }
        }
    }

    component StepButton: Rectangle {
        required property bool pressed
        required property bool hovered
        required property string symbol
        implicitWidth: 34
        radius: theme.controlRadius - 3
        color: pressed ? theme.selectionTint : hovered ? theme.controlPressed : theme.controlFill
        opacity: enabled ? 1 : 0.45
        Label {
            anchors.centerIn: parent
            text: parent.symbol
            color: parent.pressed || parent.hovered ? theme.mediaFocus : theme.text
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
    }

    component ModernSpinBox: SpinBox {
        id: spin
        editable: true
        implicitWidth: 148
        implicitHeight: theme.controlHeight
        hoverEnabled: true
        padding: 4
        opacity: enabled ? 1 : 0.55
        font.pixelSize: 14

        // The Fusion base style stacks both arrows on the right and therefore
        // reserves indicator space on the right only (leftPadding is just
        // `padding`). This control moves down to the left edge instead, so without
        // an explicit left reservation the z:2 contentItem spans straight over the
        // minus indicator and swallows its clicks (the plus column, being outside
        // the content item, still worked). Reserve both columns; deliberately not
        // mirrored-aware, because the indicators above keep their sides either way.
        leftPadding: padding + (down.indicator ? down.indicator.width : 0)
        rightPadding: padding + (up.indicator ? up.indicator.width : 0)

        contentItem: TextInput {
            z: 2
            text: spin.textFromValue(spin.value, spin.locale)
            color: theme.text
            font: spin.font
            selectionColor: theme.mediaAccent
            selectedTextColor: theme.mediaInk
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            readOnly: !spin.editable
            validator: spin.validator
            inputMethodHints: Qt.ImhDigitsOnly
        }

        up.indicator: StepButton {
            x: spin.width - width - spin.padding
            y: spin.padding
            height: spin.availableHeight
            pressed: spin.up.pressed
            hovered: spin.up.hovered
            symbol: "+"
        }

        down.indicator: StepButton {
            x: spin.padding
            y: spin.padding
            height: spin.availableHeight
            pressed: spin.down.pressed
            hovered: spin.down.hovered
            symbol: "−"
        }

        background: FieldSurface {
            focused: spin.activeFocus
            hovered: spin.hovered
        }
    }

    component SettingsPage: Item {
        id: settingsPage
        readonly property int appearanceWidth: 306
        property string oldPrivacyPin: ""
        property string newPrivacyPin: ""
        property string confirmPrivacyPin: ""
        property string tsslBackupSecretDraft: ""
        property bool updateDialogShown: false
        // Selected settings category shown in the right-hand panel.
        property int currentCategory: 0
        onCurrentCategoryChanged: {
            settingsFlick.cancelFlick()
            settingsFlick.contentY = settingsFlick.originY
        }

        // One entry per left-nav item; `groups` lists the SettingsGroup ids
        // that make up the category's right-hand content, in display order.
        readonly property var categories: [
            { title: t("settings.appearance"), groups: [appearanceGroup] },
            { title: t("settings.category.general"), groups: [desktopGroup, historyGroup, iptvGroup, privacyGroup] },
            { title: t("settings.recommendations"), groups: [recommendationsGroup] },
            { title: t("settings.webdav"), groups: [webdavGroup] },
            { title: t("settings.tsslBackup"), groups: [tsslBackupGroup] },
            { title: t("settings.updates"), groups: [updatesGroup] }
        ]

        Connections {
            target: appViewModel
            function onUpdateStateChanged() {
                if (appViewModel.updateAvailable && !settingsPage.updateDialogShown) {
                    settingsPage.updateDialogShown = true
                    updateDialog.open()
                }
            }
        }

        ModernDialog {
            id: updateDialog
            title: t("updates.latest")
            standardButtons: Dialog.Cancel
            width: Math.min(settingsPage.width - 24, 560)

            Label {
                Layout.fillWidth: true
                text: appViewModel.latestUpdateVersion
                color: theme.text
                font.pixelSize: 18
                font.bold: true
            }

            MutedText {
                Layout.fillWidth: true
                text: appViewModel.latestUpdateNotes
                visible: text.length > 0
                wrapMode: Text.WordWrap
                maximumLineCount: 10
                elide: Text.ElideRight
            }

            Repeater {
                model: appViewModel.updateAssets
                delegate: ModernButton {
                    required property var modelData
                    Layout.fillWidth: true
                    text: modelData.name + (modelData.checksumAvailable ? "" : "  [SHA-256 missing]")
                    enabled: appViewModel.updateVersionValid && !appViewModel.updateDownloading && modelData.checksumAvailable
                    onClicked: {
                        appViewModel.downloadUpdate(modelData.name)
                        updateDialog.close()
                    }
                }
            }
        }

        function savePrivacyPin() {
            if (appViewModel.changePrivacyPin(settingsPage.oldPrivacyPin, settingsPage.newPrivacyPin, settingsPage.confirmPrivacyPin)) {
                settingsPage.oldPrivacyPin = ""
                settingsPage.newPrivacyPin = ""
                settingsPage.confirmPrivacyPin = ""
            }
        }

        function tsslBackupWebDavServiceIndex() {
            var services = appViewModel.tsslBackupWebDavServices
            for (var index = 0; index < services.length; ++index) {
                if (services[index].id === appViewModel.tsslBackupWebDavServiceId)
                    return index
            }
            return -1
        }

        // Left navigation column. Selecting an item swaps the groups shown in
        // the right-hand panel; the panel itself keeps scrolling.
        RowLayout {
            anchors.fill: parent
            spacing: 18

            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: Math.max(224, Math.min(248, settingsPage.width * 0.20))
                Layout.topMargin: 2
                Layout.bottomMargin: 2
                radius: theme.panelRadius
                color: theme.surface
                border.color: theme.border

                // One selection plate serves the whole list: it slides to the row the
                // user clicked instead of each row toggling its own highlight. Declared
                // ahead of the column so it stays under the button labels, and it only
                // animates y because every row is full width and the same height.
                Rectangle {
                    id: settingsNavSelection
                    readonly property Item target: settingsNavColumn.selectedItem
                    visible: target !== null
                    x: target ? target.x + settingsNavColumn.x : 0
                    y: target ? target.y + settingsNavColumn.y : 0
                    width: target ? target.width : 0
                    height: target ? target.height : 0
                    radius: theme.controlRadius
                    color: theme.selectionTint

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 5
                        width: 3
                        height: 18
                        radius: 1.5
                        color: theme.mediaFocus
                    }

                    Behavior on y { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
                }

                ColumnLayout {
                    id: settingsNavColumn
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4
                    // The row that currently owns the selection plate.
                    property Item selectedItem: null

                    Repeater {
                        model: settingsPage.categories

                        delegate: Button {
                            id: settingsNavButton
                            required property int index
                            required property var modelData
                            readonly property bool selected: settingsPage.currentCategory === index

                            Layout.fillWidth: true
                            implicitHeight: 44
                            leftPadding: 18
                            rightPadding: 12
                            hoverEnabled: true
                            Accessible.name: modelData.title
                            onClicked: settingsPage.currentCategory = index
                            onSelectedChanged: if (selected) settingsNavColumn.selectedItem = settingsNavButton
                            Component.onCompleted: if (selected) settingsNavColumn.selectedItem = settingsNavButton

                            contentItem: Label {
                                text: settingsNavButton.modelData.title
                                color: settingsNavButton.selected ? theme.mediaFocus : theme.text
                                font.pixelSize: 14
                                font.bold: settingsNavButton.selected
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                            }

                            background: Rectangle {
                                // Hover only; the selection itself is the sliding plate below.
                                // Opacity is animated rather than color so the fade cannot ramp
                                // through black the way a "transparent" resting color would.
                                radius: theme.controlRadius
                                color: settingsNavButton.selected ? "transparent" : theme.elevatedHover
                                border.width: settingsNavButton.visualFocus ? 2 : 0
                                border.color: theme.mediaFocus
                                opacity: settingsNavButton.visualFocus || (settingsNavButton.hovered && !settingsNavButton.selected) ? 1 : 0

                                Behavior on opacity { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }

            // Keep scrollbars clear of the controls at the right edge.
            Flickable {
                id: settingsFlick
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: settingsColumn.implicitHeight + 16
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                clip: true

                ColumnLayout {
                    id: settingsColumn
                    width: Math.max(0, settingsFlick.width - 14)
                    spacing: 12

                    SectionHeader {
                        Layout.fillWidth: true
                        Layout.leftMargin: 14
                        Layout.topMargin: 8
                        title: settingsPage.categories[settingsPage.currentCategory].title
                    }

                    Repeater {
                        model: settingsPage.categories[settingsPage.currentCategory].groups

                        delegate: ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 18
                            data: [modelData]
                        }
                    }
                }
            }
        }

        // Settings groups, one per section. They are parented into the
        // right-hand panel by the Repeater above whenever their category is
        // selected.
        Item {
            visible: false
            width: 0
            height: 0

        SettingsGroup {
            id: appearanceGroup
            title: t("settings.appearance")
            showTitle: false

                SettingRow {
                    label: t("settings.theme")
                    OptionSegmentedControl {
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        options: [
                            { label: t("option.system"), value: "system" },
                            { label: t("option.dark"), value: "dark" },
                            { label: t("option.light"), value: "light" }
                        ]
                        selectedValue: appViewModel.themeMode
                        onChosen: appViewModel.themeMode = value
                    }
                }

                SettingRow {
                    label: t("settings.language")
                    ModernComboBox {
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { label: t("option.system"), value: "system" },
                            { label: t("option.zh"), value: "zh_CN" },
                            { label: t("option.en"), value: "en_US" }
                        ]
                        currentIndex: appViewModel.languageMode === "system" ? 0 : appViewModel.languageMode === "zh_CN" ? 1 : 2
                        onActivated: appViewModel.languageMode = model[index].value
                    }
                }

                SettingRow {
                    label: t("settings.interfaceFont")
                    ModernComboBox {
                        objectName: "interfaceFontPicker"
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        Accessible.name: t("settings.interfaceFont")
                        model: [t("option.systemFont")].concat(Array.from(appViewModel.interfaceFontFamilies))
                        currentIndex: appViewModel.interfaceFontFamilies.indexOf(appViewModel.interfaceFontFamily) + 1
                        onActivated: function(index) {
                            appViewModel.interfaceFontFamily = index === 0 ? "" : appViewModel.interfaceFontFamilies[index - 1]
                        }
                    }
                }

                SettingRow {
                    label: t("settings.embyHomeLayout")

                    HomeLayoutSelector {
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        selectedLayout: appViewModel.embyHomeLayout
                        onLayoutChosen: function(value) {
                            appViewModel.embyHomeLayout = value
                        }
                    }
                }

                SettingRow {
                    label: t("settings.jellyfinHomeLayout")

                    HomeLayoutSelector {
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        selectedLayout: appViewModel.jellyfinHomeLayout
                        onLayoutChosen: function(value) {
                            appViewModel.jellyfinHomeLayout = value
                        }
                    }
                }

                SettingRow {
                    label: t("settings.playerLayout")

                    HomeLayoutSelector {
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        selectedLayout: appViewModel.playerLayout
                        trendyLabel: t("option.playerTrendy")
                        traditionalLabel: t("option.playerTraditional")
                        onLayoutChosen: function(value) {
                            appViewModel.playerLayout = value
                        }
                    }
                }

                SettingRow {
                    visible: Qt.platform.os === "windows"
                    label: t("settings.videoOutputBackend")

                    ModernComboBox {
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        model: [t("option.videoOutputAuto"), t("option.videoOutputVulkan")]
                        currentIndex: appViewModel.preferVulkanVideoOutput ? 1 : 0
                        onActivated: function(index) {
                            appViewModel.preferVulkanVideoOutput = index === 1
                        }
                    }
                }

                SettingRow {
                    label: t("settings.serviceCardSize")

                    RowLayout {
                        Layout.preferredWidth: settingsPage.appearanceWidth
                        Layout.fillWidth: false
                        Layout.preferredHeight: theme.controlHeight
                        spacing: 8

                        ModernSlider {
                            id: serviceCardSizeSlider
                            Layout.fillWidth: true
                            from: 50
                            to: 150
                            stepSize: 5
                            snapMode: Slider.SnapAlways
                            value: appViewModel.serviceCardSizePercent
                            Accessible.name: t("settings.serviceCardSize")
                            onMoved: appViewModel.serviceCardSizePercent = Math.round(value)
                        }

                        Label {
                            Layout.preferredWidth: 44
                            text: Math.round(serviceCardSizeSlider.value) + "%"
                            color: theme.text
                            font.pixelSize: 14
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }

                SettingRow {
                    label: t("settings.pageTransitions")
                    ModernSwitch {
                        Accessible.name: parent.label
                        checked: appViewModel.pageTransitionsEnabled
                        onToggled: appViewModel.pageTransitionsEnabled = checked
                    }
                }
            }

            SettingsGroup {
                id: desktopGroup
                title: t("settings.desktop")

                SettingRow {
                    label: t("settings.minimizeToTray")
                    ModernSwitch {
                        Accessible.name: parent.label
                        checked: appViewModel.minimizeToTray
                        enabled: trayController.trayAvailable
                        onToggled: appViewModel.minimizeToTray = checked
                    }
                }
            }

            SettingsGroup {
                id: historyGroup
                title: t("settings.history")

                SettingRow {
                    label: t("settings.historyRetention")
                    ModernComboBox {
                        Layout.preferredWidth: 220
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { label: "7 " + t("history.days"), value: 7 },
                            { label: "14 " + t("history.days"), value: 14 },
                            { label: "30 " + t("history.days"), value: 30 },
                            { label: "60 " + t("history.days"), value: 60 },
                            { label: "90 " + t("history.days"), value: 90 },
                            { label: "180 " + t("history.days"), value: 180 },
                            { label: "365 " + t("history.days"), value: 365 }
                        ]
                        currentIndex: appViewModel.historyRetentionDays === 7 ? 0
                            : appViewModel.historyRetentionDays === 14 ? 1
                            : appViewModel.historyRetentionDays === 30 ? 2
                            : appViewModel.historyRetentionDays === 60 ? 3
                            : appViewModel.historyRetentionDays === 90 ? 4
                            : appViewModel.historyRetentionDays === 180 ? 5 : 6
                        onActivated: appViewModel.historyRetentionDays = model[index].value
                    }
                }
            }

            SettingsGroup {
                id: iptvGroup
                title: t("settings.iptv")

                SettingRow {
                    label: t("settings.iptvStreamPreference")
                    ModernComboBox {
                        Layout.preferredWidth: 260
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { label: t("iptv.preferenceQuality"), value: "quality" },
                            { label: t("iptv.preferenceDataSaver"), value: "dataSaver" }
                        ]
                        currentIndex: appViewModel.iptvStreamPreference === "dataSaver" ? 1 : 0
                        onActivated: appViewModel.iptvStreamPreference = model[index].value
                    }
                }
            }

            SettingsGroup {
                id: recommendationsGroup
                title: t("settings.recommendations")
                showTitle: false

                SettingRow {
                    label: t("settings.embyRecommendationRefresh")

                    RowLayout {
                        Layout.preferredWidth: 420
                        spacing: 10

                        MutedText {
                            Layout.fillWidth: true
                            text: appViewModel.embyRecommendationRefreshStatus
                            wrapMode: Text.WordWrap
                        }

                        ModernButton {
                            text: appViewModel.embyRecommendationRefreshing
                                ? t("recommendations.refreshing")
                                : t("recommendations.manualRefresh")
                            enabled: !appViewModel.embyRecommendationRefreshing
                            onClicked: appViewModel.refreshEmbyRecommendations()
                        }
                    }
                }

                SettingRow {
                    label: t("settings.embyRecommendationFilter")

                    ColumnLayout {
                        Layout.preferredWidth: 420
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            visible: appViewModel.embyRecommendationGenresLoading
                            spacing: 8

                            BusyIndicator {
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 22
                                running: visible
                            }

                            MutedText {
                                Layout.fillWidth: true
                                text: t("recommendations.genreLoading")
                            }
                        }

                        MutedText {
                            Layout.fillWidth: true
                            visible: !appViewModel.embyRecommendationGenresLoading
                                && appViewModel.embyRecommendationGenreOptions.length === 0
                            text: t("recommendations.genreUnavailable")
                            wrapMode: Text.WordWrap
                        }

                        GridLayout {
                            id: recommendationGenreGrid
                            Layout.fillWidth: true
                            visible: appViewModel.embyRecommendationGenreOptions.length > 0
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 6

                            Repeater {
                                model: appViewModel.embyRecommendationGenreOptions

                                delegate: ModernCheckBox {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    text: modelData.name
                                    checked: modelData.excluded
                                    onToggled: appViewModel.setEmbyRecommendationGenreExcluded(modelData.name, checked)
                                }
                            }
                        }
                    }
                }
            }

            SettingsGroup {
                id: updatesGroup
                title: t("settings.updates")
                showTitle: false

                SettingRow {
                    label: t("updates.currentVersion")
                    MutedText {
                        Layout.preferredWidth: 420
                        text: appViewModel.currentVersion
                    }
                }

                SettingRow {
                    label: t("updates.channel")
                    ModernComboBox {
                        Layout.preferredWidth: 220
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { label: t("updates.stable"), value: "stable" },
                            { label: t("updates.beta"), value: "beta" },
                            { label: t("updates.alpha"), value: "alpha" }
                        ]
                        currentIndex: appViewModel.updateChannel === "stable" ? 0 : appViewModel.updateChannel === "beta" ? 1 : 2
                        onActivated: appViewModel.updateChannel = model[index].value
                    }
                }

                SettingRow {
                    label: t("updates.automatic")
                    ModernSwitch {
                        Accessible.name: parent.label
                        checked: appViewModel.automaticUpdateCheck
                        onToggled: appViewModel.automaticUpdateCheck = checked
                    }
                }

                SettingRow {
                    label: t("updates.status")
                    RowLayout {
                        Layout.preferredWidth: 420
                        spacing: 10
                        MutedText {
                            Layout.fillWidth: true
                            text: appViewModel.updateStatus.length > 0 ? appViewModel.updateStatus : t("updates.notChecked")
                            wrapMode: Text.WordWrap
                        }
                        ModernButton {
                            text: appViewModel.updateChecking ? t("updates.checking") : t("updates.check")
                            enabled: !appViewModel.updateChecking
                            onClicked: appViewModel.checkForUpdates()
                        }
                    }
                }

                SettingRow {
                    visible: appViewModel.updateAvailable
                    label: t("updates.latest")
                    ColumnLayout {
                        Layout.preferredWidth: 420
                        spacing: 8
                        Label {
                            Layout.fillWidth: true
                            text: appViewModel.latestUpdateVersion + (appViewModel.latestUpdatePublishedAt.length > 0 ? "  " + appViewModel.latestUpdatePublishedAt : "")
                            color: theme.text
                            font.bold: true
                        }
                        MutedText {
                            Layout.fillWidth: true
                            text: appViewModel.latestUpdateNotes
                            visible: text.length > 0
                            wrapMode: Text.WordWrap
                            maximumLineCount: 8
                            elide: Text.ElideRight
                        }
                        Repeater {
                            model: appViewModel.updateAssets
                            delegate: ModernButton {
                                required property var modelData
                                Layout.fillWidth: true
                                text: modelData.name + (modelData.checksumAvailable ? "" : "  [SHA-256 missing]")
                                enabled: appViewModel.updateVersionValid && !appViewModel.updateDownloading && modelData.checksumAvailable
                                onClicked: appViewModel.downloadUpdate(modelData.name)
                            }
                        }
                        ProgressBar {
                            Layout.fillWidth: true
                            visible: appViewModel.updateDownloading
                            value: appViewModel.updateDownloadProgress
                        }
                        ModernButton {
                            visible: appViewModel.updateDownloading
                            text: t("updates.cancel")
                            onClicked: appViewModel.cancelUpdateDownload()
                        }
                    }
                }
            }

            SettingsGroup {
                id: privacyGroup
                title: t("settings.privacy")

                SettingRow {
                    label: t("settings.privacyPin")
                    ColumnLayout {
                        Layout.preferredWidth: 420
                        spacing: 8

                        MutedText {
                            Layout.fillWidth: true
                            text: appViewModel.privacyPinConfigured ? t("privacy.pinConfigured") : t("privacy.pinMissing")
                            elide: Text.ElideRight
                        }

                        ModernTextField {
                            Layout.fillWidth: true
                            visible: appViewModel.privacyPinConfigured
                            placeholderText: t("privacy.oldPin")
                            echoMode: TextInput.Password
                            inputMethodHints: Qt.ImhDigitsOnly
                            text: settingsPage.oldPrivacyPin
                            onTextChanged: settingsPage.oldPrivacyPin = text
                        }

                        ModernTextField {
                            Layout.fillWidth: true
                            placeholderText: t("privacy.newPin")
                            echoMode: TextInput.Password
                            inputMethodHints: Qt.ImhDigitsOnly
                            text: settingsPage.newPrivacyPin
                            onTextChanged: settingsPage.newPrivacyPin = text
                        }

                        ModernTextField {
                            Layout.fillWidth: true
                            placeholderText: t("privacy.confirmPin")
                            echoMode: TextInput.Password
                            inputMethodHints: Qt.ImhDigitsOnly
                            text: settingsPage.confirmPrivacyPin
                            onTextChanged: settingsPage.confirmPrivacyPin = text
                            onAccepted: settingsPage.savePrivacyPin()
                        }

                        ModernButton {
                            id: privacyPinSaveButton
                            text: appViewModel.privacyPinConfigured ? t("privacy.changePin") : t("privacy.setPin")
                            onClicked: settingsPage.savePrivacyPin()
                        }
                    }
                }
            }

            SettingsGroup {
                id: tsslBackupGroup
                title: t("settings.tsslBackup")
                showTitle: false

                SettingRow {
                    label: t("tsslBackup.format")
                    ModernComboBox {
                        Layout.preferredWidth: 260
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { label: t("tsslBackup.formatZip"), value: "zip" },
                            { label: t("tsslBackup.formatFiles"), value: "files" }
                        ]
                        currentIndex: appViewModel.tsslBackupFormat === "files" ? 1 : 0
                        onActivated: appViewModel.tsslBackupFormat = model[index].value
                    }
                }

                SettingRow {
                    label: t("tsslBackup.target")
                    ModernComboBox {
                        Layout.preferredWidth: 220
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { label: t("tsslBackup.none"), value: "none" },
                            { label: t("tsslBackup.local"), value: "local" },
                            { label: t("tsslBackup.webdav"), value: "webdav" },
                            { label: t("tsslBackup.s3"), value: "s3" }
                        ]
                        currentIndex: appViewModel.tsslBackupTarget === "local" ? 1
                            : appViewModel.tsslBackupTarget === "webdav" ? 2
                            : appViewModel.tsslBackupTarget === "s3" ? 3 : 0
                        onActivated: appViewModel.tsslBackupTarget = model[index].value
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "local"
                    label: t("tsslBackup.localPath")
                    RowLayout {
                        Layout.preferredWidth: 420
                        spacing: 8
                        ModernTextField {
                            Layout.fillWidth: true
                            readOnly: true
                            text: appViewModel.tsslBackupLocalPath
                            placeholderText: t("tsslBackup.choosePath")
                        }
                        ModernButton {
                            text: t("tsslBackup.choosePath")
                            onClicked: appViewModel.chooseTsslBackupLocalPath()
                        }
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "webdav"
                    label: t("tsslBackup.webDavService")
                    ModernComboBox {
                        Layout.preferredWidth: 420
                        textRole: "name"
                        valueRole: "id"
                        model: appViewModel.tsslBackupWebDavServices
                        currentIndex: settingsPage.tsslBackupWebDavServiceIndex()
                        onActivated: appViewModel.tsslBackupWebDavServiceId = model[index].id
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "webdav"
                    label: t("tsslBackup.remotePath")
                    ModernTextField {
                        Layout.preferredWidth: 420
                        text: appViewModel.tsslBackupWebDavPath
                        placeholderText: "Vesper/tssl"
                        onTextChanged: appViewModel.tsslBackupWebDavPath = text
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "s3"
                    label: t("tsslBackup.endpoint")
                    ModernTextField {
                        Layout.preferredWidth: 420
                        text: appViewModel.tsslBackupS3Endpoint
                        placeholderText: "https://s3.example.com"
                        onTextChanged: appViewModel.tsslBackupS3Endpoint = text
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "s3"
                    label: t("tsslBackup.bucket")
                    ModernTextField {
                        Layout.preferredWidth: 420
                        text: appViewModel.tsslBackupS3Bucket
                        onTextChanged: appViewModel.tsslBackupS3Bucket = text
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "s3"
                    label: t("tsslBackup.region")
                    ModernTextField {
                        Layout.preferredWidth: 420
                        text: appViewModel.tsslBackupS3Region
                        placeholderText: "us-east-1"
                        onTextChanged: appViewModel.tsslBackupS3Region = text
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "s3"
                    label: t("tsslBackup.prefix")
                    ModernTextField {
                        Layout.preferredWidth: 420
                        text: appViewModel.tsslBackupS3Prefix
                        placeholderText: "Vesper/tssl"
                        onTextChanged: appViewModel.tsslBackupS3Prefix = text
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "s3"
                    label: t("tsslBackup.accessKey")
                    ModernTextField {
                        Layout.preferredWidth: 420
                        text: appViewModel.tsslBackupS3AccessKey
                        onTextChanged: appViewModel.tsslBackupS3AccessKey = text
                    }
                }

                SettingRow {
                    visible: appViewModel.tsslBackupTarget === "s3"
                    label: t("tsslBackup.secret")
                    RowLayout {
                        Layout.preferredWidth: 420
                        spacing: 8
                        ModernTextField {
                            Layout.fillWidth: true
                            placeholderText: appViewModel.tsslBackupS3SecretConfigured
                                ? t("tsslBackup.secretConfigured") : t("tsslBackup.secretPlaceholder")
                            echoMode: TextInput.Password
                            text: settingsPage.tsslBackupSecretDraft
                            onTextChanged: settingsPage.tsslBackupSecretDraft = text
                        }
                        ModernButton {
                            text: t("tsslBackup.saveSecret")
                            onClicked: {
                                appViewModel.setTsslBackupS3Secret(settingsPage.tsslBackupSecretDraft)
                                settingsPage.tsslBackupSecretDraft = ""
                            }
                        }
                    }
                }

                SettingRow {
                    label: t("tsslBackup.target")
                    RowLayout {
                        Layout.preferredWidth: 420
                        spacing: 8
                        MutedText {
                            Layout.fillWidth: true
                            text: appViewModel.tsslBackupStatus.length > 0
                                ? appViewModel.tsslBackupStatus : t("tsslBackup.none")
                            wrapMode: Text.WordWrap
                        }
                        ModernButton {
                            visible: appViewModel.tsslBackupTarget !== "none"
                            text: t("tsslBackup.restore")
                            enabled: !appViewModel.tsslBackupRunning
                                && (appViewModel.tsslBackupTarget !== "local"
                                    || appViewModel.tsslBackupLocalPath.length > 0)
                            onClicked: appViewModel.restoreTsslBackup()
                        }
                        ModernButton {
                            text: appViewModel.tsslBackupRunning
                                ? (appViewModel.tsslBackupCancelable
                                    ? t("tsslBackup.cancel") : t("tsslBackup.inProgress"))
                                : t("tsslBackup.backup")
                            enabled: appViewModel.tsslBackupRunning
                                ? appViewModel.tsslBackupCancelable
                                : appViewModel.tsslBackupTarget !== "none"
                            onClicked: appViewModel.tsslBackupRunning
                                ? appViewModel.cancelTsslBackup() : appViewModel.backupTsslToConfiguredTarget()
                        }
                    }
                }
            }

            SettingsGroup {
                id: webdavGroup
                title: t("settings.webdav")
                showTitle: false

                SettingRow {
                    label: t("webdav.defaultDownload")
                    RowLayout {
                        Layout.preferredWidth: 420
                        spacing: 8
                        MutedText {
                            Layout.fillWidth: true
                            text: appViewModel.defaultDownloadDirectory.length > 0 ? appViewModel.defaultDownloadDirectory : t("webdav.noDownloadFolder")
                            elide: Text.ElideRight
                        }
                        ModernButton {
                            text: t("action.choose")
                            onClicked: appViewModel.chooseDefaultDownloadDirectory()
                        }
                    }
                }

                SettingRow {
                    label: t("webdav.showM3u8sIdentifier")
                    ModernSwitch {
                        Accessible.name: parent.label
                        checked: appViewModel.webDavShowM3u8sIdentifier
                        onToggled: appViewModel.webDavShowM3u8sIdentifier = checked
                    }
                }

                SettingRow {
                    label: t("webdav.showM3u8sSourceFileName")
                    ModernSwitch {
                        Accessible.name: parent.label
                        checked: appViewModel.webDavShowM3u8sSourceFileName
                        onToggled: appViewModel.webDavShowM3u8sSourceFileName = checked
                    }
                }
            }
        }
    }

    component SettingsGroup: Rectangle {
        id: settingsGroup
        default property alias content: groupColumn.data
        property string title: ""
        // Categories that hold several sections need a heading per section. A category
        // with only this group is already titled by the panel heading above it, so such
        // groups set showTitle: false to avoid printing the same words twice.
        property bool showTitle: true
        Layout.fillWidth: true
        radius: 12
        // Flat on the page canvas: settings sections are no longer boxed into cards.
        color: "transparent"
        border.width: 0
        implicitHeight: groupColumn.implicitHeight + 28

        ColumnLayout {
            id: groupColumn
            anchors.fill: parent
            anchors.margins: 14
            spacing: 16

            Rectangle {
                visible: settingsGroup.showTitle
                Layout.fillWidth: true
                implicitHeight: 1
                color: theme.border
            }

            Label {
                Layout.fillWidth: true
                Layout.preferredHeight: settingsGroup.showTitle ? implicitHeight : 0
                text: title
                visible: settingsGroup.showTitle
                color: theme.text
                font.pixelSize: 17
                font.bold: true
            }
        }
    }

    component SettingRow: RowLayout {
        property string label: ""
        Layout.fillWidth: true
        spacing: 18

        BodyText {
            Layout.fillWidth: true
            text: label
            wrapMode: Text.Wrap
        }
    }

    // Segmented option picker for short, fixed value sets. One thumb slides behind the
    // labels, so switching a value reads as moving a selection rather than repainting a
    // row, and every choice stays visible for comparison instead of hiding behind a
    // combo box popup.
    component OptionSegmentedControl: Rectangle {
        id: segmented
        property var options: []
        property string selectedValue: ""
        readonly property color selectedTextColor: theme.mediaFocus
        signal chosen(string value)

        Layout.preferredWidth: 220
        Layout.preferredHeight: theme.controlHeight
        radius: theme.controlRadius
        color: darkTheme ? theme.input : "#E5E5EB"
        border.color: darkTheme ? theme.border : theme.controlEdge
        opacity: enabled ? 1 : 0.55

        // Declared ahead of the segments so it paints under their labels: a segment is
        // transparent unless it is hovered, which is what lets the thumb show through.
        Rectangle {
            id: segmentedThumb
            readonly property Item target: segmentedRow.selectedItem
            visible: target !== null
            x: target ? target.x + segmentedRow.x : 0
            y: target ? target.y + segmentedRow.y : 0
            width: target ? target.width : 0
            height: target ? target.height : 0
            radius: theme.controlRadius - 3
            color: darkTheme ? "#37373F" : "#FFFFFF"
            border.color: root.withAlpha(theme.text, darkTheme ? 0.10 : 0.05)

            Behavior on x { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
        }

        RowLayout {
            id: segmentedRow
            anchors.fill: parent
            anchors.margins: 3
            spacing: 3
            // The segment that currently owns the thumb.
            property Item selectedItem: null

            Repeater {
                model: segmented.options

                delegate: Button {
                    id: segmentButton
                    required property var modelData
                    readonly property bool selected: segmented.selectedValue === modelData.value

                    Layout.fillWidth: true
                    // Split the row evenly: with fillWidth alone the implicit label
                    // widths win and the segments come out different sizes, so the thumb
                    // would resize as it slides instead of only moving.
                    Layout.preferredWidth: segmented.options.length > 0
                        ? Math.floor((segmentedRow.width
                                        - segmentedRow.spacing * (segmented.options.length - 1))
                                      / segmented.options.length)
                        : 0
                    Layout.fillHeight: true
                    padding: 0
                    hoverEnabled: true
                    Accessible.name: modelData.label
                    onClicked: segmented.chosen(modelData.value)
                    onSelectedChanged: if (selected) segmentedRow.selectedItem = segmentButton
                    Component.onCompleted: if (selected) segmentedRow.selectedItem = segmentButton

                    contentItem: Label {
                        text: segmentButton.modelData.label
                        color: segmentButton.selected ? segmented.selectedTextColor
                            : segmentButton.hovered || !darkTheme ? theme.text : theme.muted
                        font.pixelSize: 13
                        font.bold: segmentButton.selected
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight

                        // Both ends are opaque, so this ramp cannot darken like a
                        // "transparent" resting color would.
                        Behavior on color { ColorAnimation { duration: 160 } }
                    }

                    background: Rectangle {
                        radius: theme.controlRadius - 3
                        color: segmentButton.selected ? "transparent" : theme.controlHover
                        border.width: segmentButton.visualFocus ? 2 : 0
                        border.color: theme.mediaFocus
                        opacity: segmentButton.visualFocus || (segmentButton.hovered && !segmentButton.selected) ? 1 : 0

                        Behavior on opacity { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                    }
                }
            }
        }
    }

    component HomeLayoutSelector: OptionSegmentedControl {
        property string selectedLayout: "trendy"
        property string trendyLabel: t("option.homeTrendy")
        property string traditionalLabel: t("option.homeTraditional")
        signal layoutChosen(string value)

        options: [
            { label: trendyLabel, value: "trendy" },
            { label: traditionalLabel, value: "traditional" }
        ]
        selectedValue: selectedLayout
        onChosen: function(value) { layoutChosen(value) }
    }
}
