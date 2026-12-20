import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

Item {
    id: webDavRoot
    objectName: "webDavPage"

    required property var theme
    required property bool darkTheme
    required property var vm
    required property color accentColor
    required property var tFunc
    required property var formatBytesFunc
    required property var formatTimeFunc
    required property var withAlphaFunc
    signal openNewFolderDialog()

    readonly property var dav: vm.webDav
    readonly property bool animate: visible && vm.pageTransitionsEnabled
    readonly property bool compactSidebar: width < 920
    readonly property bool wideToolbar: width >= 1040
    readonly property bool showModifiedColumn: mainContentPane.width >= 680
    readonly property bool showSizeColumn: mainContentPane.width >= 540
    readonly property bool showTypeColumn: mainContentPane.width >= 840
    readonly property bool compactRows: dav.rowDensity === "compact"
    readonly property string displayedSection: pendingSection.length > 0 ? pendingSection : dav.section
    readonly property string displayedLayout: pendingLayout.length > 0 ? pendingLayout : dav.viewLayout
    readonly property bool isShortcutSection: dav.section === "favorites" || dav.section === "recent"
    readonly property bool isTransfersSection: dav.section === "transfers"
    readonly property bool isNonBrowseSection: isShortcutSection || isTransfersSection
    readonly property var navSections: [
        { id: "all", icon: "qrc:/app/icons/glyphs/webdav-folder.svg", labelKey: "webdav.sectionAll" },
        { id: "video", icon: "qrc:/app/icons/glyphs/webdav-video.svg", labelKey: "webdav.sectionVideo" },
        { id: "audio", icon: "qrc:/app/icons/glyphs/webdav-audio.svg", labelKey: "webdav.sectionAudio" },
        { id: "favorites", icon: "qrc:/app/icons/glyphs/webdav-star.svg", labelKey: "webdav.sectionFavorites" },
        { id: "recent", icon: "qrc:/app/icons/glyphs/webdav-recent.svg", labelKey: "webdav.sectionRecent" },
        { id: "transfers", icon: "qrc:/app/icons/glyphs/webdav-transfer.svg", labelKey: "action.transfers" }
    ]
    readonly property int activeNavIndex: sectionIndexFor(displayedSection)

    property string pendingSection: ""
    property string pendingLayout: ""
    property int pendingSwitchDir: 1
    property bool waitingForReveal: false
    property bool showFolderLoadingPill: false
    property real pendingGridScrollOffset: -1
    readonly property bool viewSwitching: viewSwitchOutAnim.running || waitingForReveal
    property bool pathEditActive: false
    property string copiedBadgeText: ""
    property var contextItem: ({})

    function sectionIndexFor(sectionId) {
        for (var i = 0; i < navSections.length; ++i) {
            if (navSections[i].id === sectionId) return i
        }
        return 0
    }

    function landPendingViewSwitch() {
        dirDimAnim.stop()
        contentRevealAnim.stop()
        viewSwitchOutAnim.stop()
        viewSwitchInAnim.stop()
        revealGateTimer.stop()
        waitingForReveal = false
        if (pendingSection.length > 0) {
            var sec = pendingSection
            pendingSection = ""
            dav.setSection(sec)
        }
        if (pendingLayout.length > 0) {
            var lay = pendingLayout
            pendingLayout = ""
            dav.setViewLayout(lay)
        }
        contentSlideTransform.x = 0
        contentSlideTransform.y = 0
        contentViewsLayer.opacity = !isNonBrowseSection && dav.directoryLoading && dav.hasLoadedOnce ? 0.36 : 1.0
    }

    function requestSectionSwitch(targetSection) {
        captureCurrentViewport()
        if (displayedSection === targetSection) return
        if (!animate) {
            pendingSection = ""
            pendingLayout = ""
            dav.setSection(targetSection)
            return
        }
        if (viewSwitchOutAnim.running || viewSwitchInAnim.running || waitingForReveal) {
            landPendingViewSwitch()
        }
        if (dav.section === targetSection) return
        pendingSwitchDir = sectionIndexFor(targetSection) >= sectionIndexFor(dav.section) ? 1 : -1
        pendingLayout = ""
        pendingSection = targetSection
        switchOutSlideY.to = -pendingSwitchDir * 10
        viewSwitchOutAnim.restart()
    }

    function requestLayoutSwitch(targetLayout) {
        captureCurrentViewport()
        if (displayedLayout === targetLayout) return
        if (!animate) {
            pendingLayout = ""
            dav.setViewLayout(targetLayout)
            return
        }
        if (viewSwitchOutAnim.running || viewSwitchInAnim.running || waitingForReveal) {
            landPendingViewSwitch()
        }
        if (dav.viewLayout === targetLayout) return
        pendingSwitchDir = 0
        pendingSection = ""
        pendingLayout = targetLayout
        switchOutSlideY.to = 0
        viewSwitchOutAnim.restart()
    }

    function t(key) { return tFunc(key) }
    function formatBytes(bytes) { return formatBytesFunc(bytes) }
    function formatTime(sec) { return formatTimeFunc(sec) }
    function withAlpha(c, a) { return withAlphaFunc(c, a) }

    function categoryIcon(cat) {
        switch (cat) {
        case "folder": return "qrc:/app/icons/glyphs/webdav-folder.svg"
        case "video": return "qrc:/app/icons/glyphs/webdav-video.svg"
        case "encrypted": return "qrc:/app/icons/glyphs/webdav-encrypted.svg"
        case "audio": return "qrc:/app/icons/glyphs/webdav-audio.svg"
        case "subtitle": return "qrc:/app/icons/glyphs/webdav-subtitle.svg"
        case "image": return "qrc:/app/icons/glyphs/webdav-image.svg"
        default: return "qrc:/app/icons/glyphs/webdav-file.svg"
        }
    }

    function categoryColor(cat) {
        switch (cat) {
        case "folder": return darkTheme ? "#0A84FF" : "#007AFF"
        case "video": return darkTheme ? "#5E5CE6" : "#5856D6"
        case "encrypted": return darkTheme ? "#FF9F0A" : "#E58700"
        case "audio": return darkTheme ? "#FF375F" : "#FA233B"
        case "subtitle": return darkTheme ? "#40C8E0" : "#1F9EB5"
        case "image": return darkTheme ? "#FF7A3D" : "#E85D1A"
        default: return theme.muted
        }
    }

    function categoryLabel(cat, fileName) {
        switch (cat) {
        case "folder": return t("webdav.folder")
        case "encrypted": {
            var dot = fileName ? fileName.lastIndexOf(".") : -1
            return dot >= 0 ? fileName.substring(dot + 1).toUpperCase() : t("webdav.typeEncrypted")
        }
        case "video": return t("webdav.video")
        case "audio": return t("webdav.audio")
        case "subtitle": return t("webdav.typeSubtitle")
        case "image": return t("webdav.typeImage")
        default: return t("webdav.typeFile")
        }
    }

    function fileExtensionBadge(fileName, cat) {
        if (cat === "folder") return t("webdav.folder")
        var dot = fileName ? fileName.lastIndexOf(".") : -1
        if (dot >= 0 && dot < fileName.length - 1) {
            return fileName.substring(dot + 1).toUpperCase()
        }
        return categoryLabel(cat, fileName)
    }

    function formatModified(epochMs) {
        if (!epochMs || epochMs <= 0) return "—"
        var d = new Date(epochMs)
        if (isNaN(d.getTime())) return "—"
        var yyyy = d.getFullYear()
        var mm = String(d.getMonth() + 1).padStart(2, "0")
        var dd = String(d.getDate()).padStart(2, "0")
        var hh = String(d.getHours()).padStart(2, "0")
        var mi = String(d.getMinutes()).padStart(2, "0")
        return yyyy + "-" + mm + "-" + dd + " " + hh + ":" + mi
    }

    function mediaResolution(width, height) {
        if (!width || !height) return ""
        if (height >= 2160) return "4K"
        if (height >= 1440) return "1440p"
        if (height >= 1080) return "1080p"
        if (height >= 720) return "720p"
        return height + "p"
    }

    function mediaSummary(width, height, videoCodec, audioCodec, hdr) {
        var parts = []
        var resolution = mediaResolution(width, height)
        if (resolution.length > 0) parts.push(resolution)
        if (videoCodec && videoCodec.length > 0) parts.push(videoCodec.toUpperCase())
        if (audioCodec && audioCodec.length > 0) parts.push(audioCodec.toUpperCase())
        if (hdr) parts.push("HDR")
        return parts.join(" · ")
    }

    function formatBitrate(bits) {
        if (!bits || bits <= 0) return "—"
        if (bits >= 1000000000) return (bits / 1000000000).toFixed(1) + " Gb/s"
        if (bits >= 1000000) return (bits / 1000000).toFixed(1) + " Mb/s"
        if (bits >= 1000) return Math.round(bits / 1000) + " kb/s"
        return bits + " b/s"
    }

    function activeScrollView() {
        if (dav.section === "audio") return musicTrackList
        if ((dav.section === "video" || dav.section === "all") && dav.viewLayout === "grid") return mediaGridView
        return fileListView
    }

    function captureCurrentViewport() {
        var view = activeScrollView()
        if (view) {
            dav.saveViewportState(Math.max(0, view.contentY - view.originY), "")
        }
    }

    function applyScrollOffset(view, offset) {
        if (!view) return
        var maxScroll = Math.max(0, view.contentHeight - view.height)
        view.contentY = view.originY + Math.min(maxScroll, Math.max(0, offset))
    }

    function scheduleViewportRestore(offset) {
        var targetOffset = offset >= 0 ? offset : 0
        var view = activeScrollView()
        if (view === mediaGridView) {
            pendingGridScrollOffset = targetOffset
            gridScrollSettleTimer.restart()
        }
        Qt.callLater(function() {
            var currentView = webDavRoot.activeScrollView()
            if (!currentView) return
            if (currentView.forceLayout) {
                currentView.forceLayout()
            }
            webDavRoot.applyScrollOffset(currentView, targetOffset)
        })
    }

    function triggerCopyToast(text) {
        dav.copyToClipboard(text)
        copiedBadgeText = t("webdav.copied")
        copiedToastTimer.restart()
    }

    function openContextMenuFor(itemData, anchorItem) {
        contextItem = itemData
        itemContextMenu.popup(anchorItem, 0, anchorItem ? anchorItem.height : 0)
    }

    Timer {
        id: copiedToastTimer
        interval: 1600
        onTriggered: webDavRoot.copiedBadgeText = ""
    }

    // Inline reusable monochrome SVG glyph (matches Main.qml MonochromeIcon).
    component DavGlyph: Item {
        id: glyphItem
        property url source
        property color iconColor: webDavRoot.theme.text
        Image {
            id: glyphSrc
            anchors.fill: parent
            source: glyphItem.source
            sourceSize.width: Math.max(1, Math.round(width * 2))
            sourceSize.height: Math.max(1, Math.round(height * 2))
            fillMode: Image.PreserveAspectFit
            visible: false
        }
        MultiEffect {
            anchors.fill: parent
            source: glyphSrc
            autoPaddingEnabled: false
            colorization: 1
            colorizationColor: glyphItem.iconColor
        }
    }

    // Zero-overflow rounded cover surface (supports independent top/bottom radii on hardware & software backends).
    component DavRoundedCover: Item {
        id: coverSurface
        property string imageUrl: ""
        property real topRadius: 10
        property real bottomRadius: 10
        property color accent: webDavRoot.accentColor
        property url glyphSource: ""
        property int glyphSize: 28
        property bool emblemMode: false
        readonly property bool useGpuMask: GraphicsInfo.api !== GraphicsInfo.Software
        readonly property bool hasReadyImage: imageUrl.length > 0 && coverImage.status === Image.Ready

        // Soft Apple-style tinted backdrop with exact corner radii
        Rectangle {
            anchors.fill: parent
            topLeftRadius: coverSurface.topRadius
            topRightRadius: coverSurface.topRadius
            bottomLeftRadius: coverSurface.bottomRadius
            bottomRightRadius: coverSurface.bottomRadius
            antialiasing: true
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop {
                    position: 0.0
                    color: webDavRoot.withAlpha(coverSurface.accent, webDavRoot.darkTheme ? 0.24 : 0.14)
                }
                GradientStop {
                    position: 1.0
                    color: webDavRoot.withAlpha(coverSurface.accent, webDavRoot.darkTheme ? 0.09 : 0.05)
                }
            }
        }

        Image {
            id: coverImage
            anchors.fill: parent
            source: coverSurface.imageUrl
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
            visible: !coverSurface.useGpuMask && coverSurface.hasReadyImage
        }

        Rectangle {
            id: coverMask
            anchors.fill: parent
            topLeftRadius: coverSurface.topRadius
            topRightRadius: coverSurface.topRadius
            bottomLeftRadius: coverSurface.bottomRadius
            bottomRightRadius: coverSurface.bottomRadius
            antialiasing: true
            color: "#ffffff"
            visible: false
            layer.enabled: coverSurface.useGpuMask && coverSurface.hasReadyImage
            layer.smooth: true
        }

        MultiEffect {
            anchors.fill: parent
            visible: coverSurface.useGpuMask && coverSurface.hasReadyImage
            source: coverImage
            autoPaddingEnabled: false
            maskEnabled: true
            maskSource: coverMask
        }

        // Apple-style frosted squircle emblem when no cover image is available
        Rectangle {
            visible: !coverSurface.hasReadyImage && coverSurface.emblemMode && coverSurface.glyphSource.toString().length > 0
            anchors.centerIn: parent
            width: Math.max(46, coverSurface.glyphSize + 24)
            height: width
            radius: Math.round(width * 0.28)
            antialiasing: true
            color: webDavRoot.darkTheme
                ? webDavRoot.withAlpha("#ffffff", 0.09)
                : webDavRoot.withAlpha("#ffffff", 0.78)
            border.color: webDavRoot.darkTheme
                ? webDavRoot.withAlpha("#ffffff", 0.14)
                : webDavRoot.withAlpha(coverSurface.accent, 0.20)
            border.width: 1

            DavGlyph {
                anchors.centerIn: parent
                width: coverSurface.glyphSize
                height: coverSurface.glyphSize
                source: coverSurface.glyphSource
                iconColor: coverSurface.accent
            }
        }

        // Plain centered Apple glyph for compact cover containers (e.g. folder chips)
        DavGlyph {
            visible: !coverSurface.hasReadyImage && !coverSurface.emblemMode && coverSurface.glyphSource.toString().length > 0
            anchors.centerIn: parent
            width: coverSurface.glyphSize
            height: coverSurface.glyphSize
            source: coverSurface.glyphSource
            iconColor: coverSurface.accent
        }
    }

    // Apple/macOS-style rounded popover menu with soft shadow & smooth enter/exit transitions.
    component DavMenu: Menu {
        id: davMenu
        topPadding: 6
        bottomPadding: 6
        leftPadding: 6
        rightPadding: 6
        margins: 8
        transformOrigin: Popup.Top

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: webDavRoot.animate ? 130 : 0; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: webDavRoot.animate ? 150 : 0; easing.type: Easing.OutCubic }
            }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: webDavRoot.animate ? 90 : 0; easing.type: Easing.InQuad }
        }

        background: Item {
            implicitWidth: 196
            implicitHeight: 40

            // Soft multi-layer ambient shadow (works identically on hardware & software renderers)
            Repeater {
                model: 5
                delegate: Rectangle {
                    required property int index
                    anchors.fill: parent
                    anchors.margins: -(index + 1) * 1.4
                    transform: Translate { y: 2 + index * 1.1 }
                    radius: 13 + (index + 1) * 1.4
                    color: Qt.rgba(0.02, 0.03, 0.06,
                        (webDavRoot.darkTheme ? 0.14 : 0.045) * (1 - index / 5))
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: 13
                antialiasing: true
                color: webDavRoot.darkTheme ? "#20242C" : "#FFFFFF"
                border.color: webDavRoot.darkTheme
                    ? webDavRoot.withAlpha("#ffffff", 0.13)
                    : webDavRoot.withAlpha("#0f172a", 0.10)
                border.width: 1
            }
        }
    }

    component DavMenuItem: MenuItem {
        id: davMenuItem
        property bool checkedMark: false
        property bool showCheckColumn: false
        property url glyphSource: ""
        property color glyphTint: webDavRoot.theme.muted

        implicitWidth: Math.max(184, itemRow.implicitWidth + 24)
        implicitHeight: visible ? 34 : 0
        height: visible ? 34 : 0
        padding: 0
        hoverEnabled: true

        background: Rectangle {
            radius: 8
            antialiasing: true
            color: davMenuItem.highlighted
                ? (davMenuItem.checkedMark
                    ? webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.24 : 0.14)
                    : webDavRoot.theme.elevatedHover)
                : (davMenuItem.checkedMark
                    ? webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.12 : 0.07)
                    : "transparent")
            Behavior on color { enabled: webDavRoot.animate; ColorAnimation { duration: 90 } }
        }

        contentItem: RowLayout {
            id: itemRow
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 12
            spacing: 9

            Item {
                visible: davMenuItem.showCheckColumn || davMenuItem.glyphSource.toString().length > 0
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                Layout.alignment: Qt.AlignVCenter

                DavGlyph {
                    anchors.centerIn: parent
                    width: 14; height: 14
                    visible: davMenuItem.checkedMark
                    source: "qrc:/app/icons/glyphs/check.svg"
                    iconColor: webDavRoot.accentColor
                }
                DavGlyph {
                    anchors.centerIn: parent
                    width: 15; height: 15
                    visible: !davMenuItem.checkedMark && davMenuItem.glyphSource.toString().length > 0
                    source: davMenuItem.glyphSource
                    iconColor: davMenuItem.highlighted ? webDavRoot.theme.text : davMenuItem.glyphTint
                }
            }

            Label {
                Layout.fillWidth: true
                text: davMenuItem.text
                color: davMenuItem.checkedMark ? webDavRoot.accentColor : webDavRoot.theme.text
                font.pixelSize: 13
                font.weight: davMenuItem.checkedMark ? Font.DemiBold : Font.Normal
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }

    component DavMenuSeparator: MenuSeparator {
        implicitHeight: visible ? 11 : 0
        height: visible ? 11 : 0
        topPadding: 5
        bottomPadding: 5
        leftPadding: 10
        rightPadding: 10
        contentItem: Rectangle {
            implicitHeight: 1
            color: webDavRoot.withAlpha(webDavRoot.theme.text, webDavRoot.darkTheme ? 0.10 : 0.08)
        }
    }

    component DavActionButton: Button {
        id: davBtn
        property url iconSource
        property color iconTint: webDavRoot.theme.text
        property bool primary: false
        property bool activeState: false
        property string tooltipText: ""
        property real glyphSize: 16
        property bool spinIcon: false

        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        implicitHeight: 34
        leftPadding: text.length > 0 ? 11 : 8
        rightPadding: text.length > 0 ? 11 : 8
        topPadding: 0
        bottomPadding: 0
        scale: down ? 0.97 : 1.0
        opacity: enabled ? 1.0 : 0.45
        Accessible.name: tooltipText.length > 0 ? tooltipText : text
        ToolTip.visible: tooltipText.length > 0 && hovered
        ToolTip.text: tooltipText

        Behavior on scale { enabled: webDavRoot.animate; NumberAnimation { duration: 100 } }

        background: Rectangle {
            radius: 9
            color: davBtn.primary
                ? (davBtn.hovered ? Qt.lighter(webDavRoot.accentColor, 1.08) : webDavRoot.accentColor)
                : davBtn.activeState
                    ? webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.22 : 0.13)
                    : (davBtn.hovered ? webDavRoot.theme.elevatedHover : webDavRoot.theme.elevated)
            border.color: davBtn.visualFocus
                ? webDavRoot.accentColor
                : davBtn.primary
                    ? "transparent"
                    : davBtn.activeState
                        ? webDavRoot.withAlpha(webDavRoot.accentColor, 0.55)
                        : webDavRoot.theme.border
            Behavior on color { enabled: webDavRoot.animate; ColorAnimation { duration: 120 } }
        }

        contentItem: RowLayout {
            spacing: davBtn.text.length > 0 && davBtn.iconSource.toString().length > 0 ? 6 : 0
            DavGlyph {
                visible: davBtn.iconSource.toString().length > 0
                Layout.preferredWidth: davBtn.glyphSize
                Layout.preferredHeight: davBtn.glyphSize
                Layout.alignment: Qt.AlignVCenter
                source: davBtn.iconSource
                iconColor: davBtn.primary ? "#ffffff"
                    : davBtn.activeState ? webDavRoot.accentColor : davBtn.iconTint
                RotationAnimation on rotation {
                    running: davBtn.spinIcon
                    from: 0; to: 360; duration: 900; loops: Animation.Infinite
                }
            }
            Label {
                visible: davBtn.text.length > 0
                text: davBtn.text
                color: davBtn.primary ? "#ffffff"
                    : davBtn.activeState ? webDavRoot.accentColor : webDavRoot.theme.text
                font.pixelSize: 13
                font.weight: davBtn.primary || davBtn.activeState ? Font.DemiBold : Font.Medium
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }

    // Keyboard shortcuts scoped strictly to WebDAV view when no text field holds focus.
    readonly property bool shortcutsActive: visible && vm.currentView === "webdav"
    readonly property bool textInputFocused: searchField.activeFocus || pathEditField.activeFocus

    Shortcut {
        sequences: [StandardKey.Find]
        enabled: webDavRoot.shortcutsActive && !webDavRoot.isNonBrowseSection
        onActivated: {
            searchField.forceActiveFocus()
            searchField.selectAll()
        }
    }
    Shortcut {
        sequences: [Qt.platform.os === "osx" ? "Meta+L" : "Ctrl+L"]
        enabled: webDavRoot.shortcutsActive && !webDavRoot.isNonBrowseSection
        onActivated: {
            webDavRoot.pathEditActive = true
            pathEditField.text = dav.currentPath
            pathEditField.forceActiveFocus()
            pathEditField.selectAll()
        }
    }
    Shortcut {
        sequences: [StandardKey.Refresh, "F5"]
        enabled: webDavRoot.shortcutsActive && !webDavRoot.textInputFocused && !webDavRoot.isTransfersSection
        onActivated: vm.refreshWebDavDirectory()
    }
    Shortcut {
        sequences: [Qt.platform.os === "osx" ? "Meta+[" : "Alt+Left"]
        enabled: webDavRoot.shortcutsActive && !webDavRoot.textInputFocused
            && (dav.canGoBack || (webDavRoot.isTransfersSection && vm.selectedTransferGroupId.length > 0))
        onActivated: {
            if (webDavRoot.isTransfersSection && vm.selectedTransferGroupId.length > 0) {
                vm.closeTransferGroup()
                return
            }
            webDavRoot.captureCurrentViewport()
            dav.goBack()
        }
    }
    Shortcut {
        sequences: [Qt.platform.os === "osx" ? "Meta+]" : "Alt+Right"]
        enabled: webDavRoot.shortcutsActive && !webDavRoot.textInputFocused && dav.canGoForward
        onActivated: {
            webDavRoot.captureCurrentViewport()
            dav.goForward()
        }
    }

    // Mouse side buttons (Back / Forward) anywhere over the WebDAV page.
    TapHandler {
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        onTapped: function(eventPoint, button) {
            if (button === Qt.BackButton) {
                if (webDavRoot.isTransfersSection && vm.selectedTransferGroupId.length > 0) {
                    vm.closeTransferGroup()
                    return
                }
                if (dav.canGoBack) {
                    webDavRoot.captureCurrentViewport()
                    dav.goBack()
                }
            } else if (button === Qt.ForwardButton && dav.canGoForward) {
                webDavRoot.captureCurrentViewport()
                dav.goForward()
            }
        }
    }

    // Subtle directional slide on directory navigation & viewport scroll restore.
    Timer {
        id: gridScrollSettleTimer
        interval: 260
        onTriggered: webDavRoot.pendingGridScrollOffset = -1
    }

    Timer {
        id: loadingPillTimer
        interval: 85
        onTriggered: {
            if (dav.directoryLoading && dav.hasLoadedOnce && !webDavRoot.isNonBrowseSection) {
                webDavRoot.showFolderLoadingPill = true
            }
        }
    }

    Connections {
        target: dav
        function onLoadingStateChanged() {
            if (dav.directoryLoading && dav.hasLoadedOnce && !webDavRoot.isNonBrowseSection) {
                loadingPillTimer.restart()
                if (webDavRoot.animate) {
                    dirDimAnim.to = 0.36
                    dirDimAnim.restart()
                } else {
                    contentViewsLayer.opacity = 0.36
                }
            } else {
                loadingPillTimer.stop()
                webDavRoot.showFolderLoadingPill = false
                if (!webDavRoot.viewSwitching && !contentRevealAnim.running) {
                    if (webDavRoot.animate) {
                        dirDimAnim.to = 1.0
                        dirDimAnim.restart()
                    } else {
                        contentViewsLayer.opacity = 1.0
                    }
                }
            }
        }
        function onLocationChanged() {
            webDavRoot.pathEditActive = false
            loadingPillTimer.stop()
            webDavRoot.showFolderLoadingPill = false
            if (webDavRoot.animate && dav.navigationDirection !== 0 && !webDavRoot.viewSwitching) {
                dirDimAnim.stop()
                contentSlideTransform.y = 0
                contentSlideAnim.from = dav.navigationDirection > 0 ? 20 : -20
                contentRevealAnim.restart()
            } else if (!webDavRoot.viewSwitching) {
                dirDimAnim.stop()
                contentSlideTransform.x = 0
                contentSlideTransform.y = 0
                contentViewsLayer.opacity = 1.0
            }
        }
        function onViewportRestoreRequested() {
            if (dav.pendingRestoreScrollY >= 0) {
                webDavRoot.scheduleViewportRestore(dav.pendingRestoreScrollY)
            }
        }
    }

    NumberAnimation {
        id: dirDimAnim
        target: contentViewsLayer
        property: "opacity"
        duration: 130
        easing.type: Easing.OutCubic
    }

    // Two-stage handoff for sidebar section & layout switches:
    // fade out old view -> commit C++ model in hidden slot -> wait 2 polish ticks -> slide/fade in.
    SequentialAnimation {
        id: viewSwitchOutAnim
        ParallelAnimation {
            NumberAnimation {
                id: switchOutSlideY
                target: contentSlideTransform
                property: "y"
                to: -10
                duration: 105
                easing.type: Easing.OutQuad
            }
            NumberAnimation {
                target: contentViewsLayer
                property: "opacity"
                to: 0.0
                duration: 105
                easing.type: Easing.OutQuad
            }
        }
        ScriptAction {
            script: {
                if (webDavRoot.pendingSection.length > 0) {
                    var sec = webDavRoot.pendingSection
                    webDavRoot.pendingSection = ""
                    dav.setSection(sec)
                }
                if (webDavRoot.pendingLayout.length > 0) {
                    var lay = webDavRoot.pendingLayout
                    webDavRoot.pendingLayout = ""
                    dav.setViewLayout(lay)
                }
                contentSlideTransform.x = 0
                contentSlideTransform.y = webDavRoot.pendingSwitchDir * 12
                webDavRoot.waitingForReveal = true
                revealGateTimer.restart()
            }
        }
    }

    Timer {
        id: revealGateTimer
        interval: 16
        repeat: true
        property int elapsedMs: 0
        property int settledTicks: 0
        onRunningChanged: {
            if (!running) {
                elapsedMs = 0
                settledTicks = 0
            }
        }
        onTriggered: {
            elapsedMs += interval
            var view = webDavRoot.isTransfersSection
                ? (vm.selectedTransferGroupId.length > 0 ? webDavTransferDetailList : webDavTransferList)
                : webDavRoot.isShortcutSection
                    ? shortcutsListView
                    : webDavRoot.activeScrollView()
            var ready = !view || view.count === 0
                || (view.contentItem && view.contentItem.children.length > 0)
            if (ready) {
                settledTicks += 1
            } else {
                settledTicks = 0
            }
            if (settledTicks >= 2 || elapsedMs >= 260) {
                revealGateTimer.stop()
                webDavRoot.waitingForReveal = false
                viewSwitchInAnim.restart()
            }
        }
    }

    ParallelAnimation {
        id: viewSwitchInAnim
        NumberAnimation {
            target: contentSlideTransform
            property: "y"
            to: 0
            duration: 175
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: contentViewsLayer
            property: "opacity"
            from: 0.0
            to: !webDavRoot.isNonBrowseSection && dav.directoryLoading && dav.hasLoadedOnce ? 0.36 : 1.0
            duration: 165
            easing.type: Easing.OutCubic
        }
    }

    ParallelAnimation {
        id: contentRevealAnim
        NumberAnimation {
            id: contentSlideAnim
            target: contentSlideTransform
            property: "x"
            to: 0
            duration: 210
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: contentViewsLayer
            property: "opacity"
            from: 0.36
            to: 1.0
            duration: 185
            easing.type: Easing.OutCubic
        }
    }

    // Keep the WebDAV surface visually distinct from the surrounding page
    // while retaining the shared Vesper theme tokens.
    Rectangle {
        z: -2
        anchors.fill: parent
        color: webDavRoot.theme.bg
    }
    Rectangle {
        z: -1
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.045 : 0.025) }
            GradientStop { position: 0.42; color: "transparent" }
            GradientStop { position: 1.0; color: webDavRoot.withAlpha(webDavRoot.theme.text, webDavRoot.darkTheme ? 0.018 : 0.012) }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ==================== LEFT SIDEBAR ====================
        ColumnLayout {
            id: sidebarColumn
            Layout.preferredWidth: webDavRoot.compactSidebar ? 58 : 204
            Layout.maximumWidth: Layout.preferredWidth
            Layout.fillHeight: true
            Layout.rightMargin: webDavRoot.compactSidebar ? 8 : 16
            spacing: 6

            Label {
                Layout.leftMargin: 12
                Layout.bottomMargin: 4
                text: webDavRoot.t("webdav.library")
                visible: !webDavRoot.compactSidebar
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: webDavRoot.theme.muted
            }

            // Navigation rail with Navidrome-style sliding selection pill.
            Item {
                id: sidebarRail
                readonly property int rowHeight: 40
                readonly property int step: rowHeight + 4
                Layout.fillWidth: true
                Layout.preferredHeight: webDavRoot.navSections.length * step - 4

                Rectangle {
                    objectName: "webDavNavSelection"
                    width: parent.width
                    height: sidebarRail.rowHeight
                    radius: 11
                    y: Math.max(0, webDavRoot.activeNavIndex) * sidebarRail.step
                    color: webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.20 : 0.11)
                    border.width: 1
                    border.color: webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.28 : 0.20)
                    Behavior on y {
                        enabled: webDavRoot.animate
                        NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
                    }
                }

                Repeater {
                    model: webDavRoot.navSections
                    delegate: Button {
                        id: navBtn
                        required property int index
                        required property var modelData
                        objectName: "webDavNav_" + modelData.id
                        readonly property bool chosen: webDavRoot.activeNavIndex === index
                        width: sidebarRail.width
                        height: sidebarRail.rowHeight
                        y: index * sidebarRail.step
                        hoverEnabled: true
                        text: webDavRoot.t(modelData.labelKey)
                        Accessible.name: text + (modelData.id === "transfers" && vm.activeTransferCount > 0
                            ? " (" + vm.activeTransferCount + ")" : "")
                        ToolTip.visible: webDavRoot.compactSidebar && hovered
                        ToolTip.text: Accessible.name
                        onClicked: webDavRoot.requestSectionSwitch(modelData.id)
                        background: Rectangle {
                            radius: 11
                            color: webDavRoot.withAlpha(webDavRoot.theme.elevatedHover,
                                navBtn.hovered && !navBtn.chosen ? 0.72 : 0)
                            border.color: navBtn.visualFocus ? webDavRoot.accentColor : "transparent"
                            Behavior on color { enabled: webDavRoot.animate; ColorAnimation { duration: 120 } }
                        }
                        contentItem: RowLayout {
                            spacing: 10
                            DavGlyph {
                                Layout.leftMargin: webDavRoot.compactSidebar ? 0 : 6
                                Layout.alignment: Qt.AlignCenter
                                Layout.preferredWidth: 19
                                Layout.preferredHeight: 19
                                source: navBtn.modelData.icon
                                iconColor: (navBtn.chosen || (navBtn.modelData.id === "transfers" && vm.activeTransferCount > 0))
                                    ? webDavRoot.accentColor : webDavRoot.theme.muted
                                scale: navBtn.down ? 0.90 : navBtn.chosen ? 1.06 : 1.0
                                Behavior on scale { enabled: webDavRoot.animate; NumberAnimation { duration: 160 } }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: !webDavRoot.compactSidebar
                                text: navBtn.text
                                color: navBtn.chosen ? webDavRoot.accentColor : webDavRoot.theme.text
                                font.pixelSize: 14
                                font.weight: navBtn.chosen ? Font.DemiBold : Font.Medium
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                visible: navBtn.modelData.id === "transfers"
                                    && vm.activeTransferCount > 0 && !webDavRoot.compactSidebar
                                Layout.preferredHeight: 20
                                Layout.preferredWidth: Math.max(22, transferBadgeLabel.implicitWidth + 10)
                                Layout.rightMargin: 4
                                radius: 10
                                color: webDavRoot.accentColor
                                Label {
                                    id: transferBadgeLabel
                                    anchors.centerIn: parent
                                    text: String(vm.activeTransferCount)
                                    color: "#ffffff"
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                            }
                        }
                    }
                }
            }

            Item { Layout.fillHeight: true }

            // Optional WebDAV Quota panel (only shown when server reports RFC 4331 quota).
            Rectangle {
                visible: dav.hasQuota && !webDavRoot.compactSidebar
                Layout.fillWidth: true
                Layout.bottomMargin: 4
                implicitHeight: quotaCol.implicitHeight + 20
                radius: 11
                color: webDavRoot.theme.elevated
                border.color: webDavRoot.theme.border

                ColumnLayout {
                    id: quotaCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    Label {
                        text: webDavRoot.t("webdav.storageSpace")
                        color: webDavRoot.theme.muted
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 5
                        radius: 2.5
                        color: webDavRoot.withAlpha(webDavRoot.theme.text, 0.10)
                        visible: dav.quotaUsedBytes >= 0 && dav.quotaAvailableBytes >= 0
                            && (dav.quotaUsedBytes + dav.quotaAvailableBytes) > 0
                        Rectangle {
                            height: parent.height
                            radius: 2.5
                            width: parent.width * Math.max(0, Math.min(1,
                                dav.quotaUsedBytes / Math.max(1, dav.quotaUsedBytes + dav.quotaAvailableBytes)))
                            color: webDavRoot.accentColor
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: dav.quotaUsedBytes >= 0 && dav.quotaAvailableBytes >= 0
                            ? webDavRoot.t("webdav.storageUsed")
                                .arg(webDavRoot.formatBytes(dav.quotaUsedBytes))
                                .arg(webDavRoot.formatBytes(dav.quotaUsedBytes + dav.quotaAvailableBytes))
                            : dav.quotaAvailableBytes >= 0
                                ? webDavRoot.t("webdav.storageAvailable").arg(webDavRoot.formatBytes(dav.quotaAvailableBytes))
                                : webDavRoot.formatBytes(dav.quotaUsedBytes)
                        color: webDavRoot.theme.text
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
            }
        }

        // Sidebar divider
        Rectangle {
            Layout.fillHeight: true
            implicitWidth: 1
            color: webDavRoot.theme.border
        }

        // ==================== MAIN CONTENT PANE ====================
        ColumnLayout {
            id: mainContentPane
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: dav.detailsOpen && !webDavRoot.isTransfersSection ? 12 : 0
            spacing: 12

            // ---------- Row 1: Breadcrumb / Path Bar ----------
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: !webDavRoot.isNonBrowseSection

                DavActionButton {
                    objectName: "webDavBackButton"
                    implicitWidth: 32
                    implicitHeight: 32
                    text: "\u2039"
                    enabled: dav.canGoBack
                    tooltipText: webDavRoot.t("webdav.goBack")
                    onClicked: {
                        webDavRoot.captureCurrentViewport()
                        dav.goBack()
                    }
                }

                DavActionButton {
                    objectName: "webDavForwardButton"
                    implicitWidth: 32
                    implicitHeight: 32
                    text: "\u203A"
                    enabled: dav.canGoForward
                    tooltipText: webDavRoot.t("webdav.goForward")
                    onClicked: {
                        webDavRoot.captureCurrentViewport()
                        dav.goForward()
                    }
                }

                // Breadcrumbs or editable path input
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    radius: 9
                    color: webDavRoot.pathEditActive ? webDavRoot.theme.input : webDavRoot.theme.elevated
                    border.color: webDavRoot.pathEditActive ? webDavRoot.accentColor : webDavRoot.theme.border
                    clip: true

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 4
                        visible: !webDavRoot.pathEditActive

                        readonly property var crumbs: dav.breadcrumbs || []
                        readonly property bool collapsed: crumbs.length > 4

                        // Root crumb
                        Button {
                            visible: parent.crumbs.length > 0
                            implicitHeight: 26
                            padding: 4
                            hoverEnabled: true
                            text: parent.crumbs.length > 0 ? parent.crumbs[0].label : ""
                            background: Rectangle {
                                radius: 6
                                color: parent.hovered ? webDavRoot.theme.elevatedHover : "transparent"
                            }
                            contentItem: Label {
                                text: parent.text
                                color: parent.parent.crumbs.length === 1 ? webDavRoot.theme.text : webDavRoot.theme.muted
                                font.pixelSize: 13
                                font.weight: parent.parent.crumbs.length === 1 ? Font.DemiBold : Font.Medium
                                elide: Text.ElideRight
                            }
                            onClicked: {
                                webDavRoot.captureCurrentViewport()
                                dav.navigateToBreadcrumb(0)
                            }
                        }

                        // Collapsed middle menu when path depth > 4
                        Label {
                            visible: parent.collapsed
                            text: "\u203A"
                            color: webDavRoot.theme.subtle
                            font.pixelSize: 13
                        }
                        Button {
                            id: collapsedCrumbsBtn
                            visible: parent.collapsed
                            implicitHeight: 26
                            padding: 4
                            hoverEnabled: true
                            text: "…"
                            background: Rectangle {
                                radius: 6
                                color: collapsedCrumbsBtn.hovered ? webDavRoot.theme.elevatedHover : "transparent"
                            }
                            contentItem: Label {
                                text: "…"
                                color: webDavRoot.theme.muted
                                font.pixelSize: 13
                                font.bold: true
                            }
                            onClicked: collapsedCrumbsMenu.popup(collapsedCrumbsBtn, 0, collapsedCrumbsBtn.height + 6)
                            DavMenu {
                                id: collapsedCrumbsMenu
                                Repeater {
                                    model: {
                                        var list = dav.breadcrumbs || []
                                        if (list.length <= 4) return []
                                        return list.slice(1, list.length - 2)
                                    }
                                    delegate: DavMenuItem {
                                        required property var modelData
                                        glyphSource: "qrc:/app/icons/glyphs/webdav-folder.svg"
                                        glyphTint: webDavRoot.categoryColor("folder")
                                        text: modelData.label
                                        onTriggered: {
                                            webDavRoot.captureCurrentViewport()
                                            dav.navigateToBreadcrumb(modelData.index)
                                        }
                                    }
                                }
                            }
                        }

                        // Visible trailing crumbs
                        Repeater {
                            model: {
                                var list = dav.breadcrumbs || []
                                if (list.length <= 1) return []
                                if (list.length <= 4) return list.slice(1)
                                return list.slice(list.length - 2)
                            }
                            delegate: RowLayout {
                                required property var modelData
                                spacing: 4
                                Label {
                                    text: "\u203A"
                                    color: webDavRoot.theme.subtle
                                    font.pixelSize: 13
                                }
                                Button {
                                    id: crumbBtn
                                    implicitHeight: 26
                                    padding: 4
                                    hoverEnabled: true
                                    text: modelData.label
                                    Layout.maximumWidth: 200
                                    background: Rectangle {
                                        radius: 6
                                        color: crumbBtn.hovered ? webDavRoot.theme.elevatedHover : "transparent"
                                    }
                                    contentItem: Label {
                                        text: crumbBtn.text
                                        color: modelData.isCurrent ? webDavRoot.theme.text : webDavRoot.theme.muted
                                        font.pixelSize: 13
                                        font.weight: modelData.isCurrent ? Font.DemiBold : Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    onClicked: {
                                        webDavRoot.captureCurrentViewport()
                                        dav.navigateToBreadcrumb(modelData.index)
                                    }
                                }
                            }
                        }

                        // Clicking empty tail of breadcrumb bar enters inline path editing
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.IBeamCursor
                                onClicked: {
                                    webDavRoot.pathEditActive = true
                                    pathEditField.text = dav.currentPath
                                    pathEditField.forceActiveFocus()
                                    pathEditField.selectAll()
                                }
                            }
                        }

                        // Account badge
                        Rectangle {
                            visible: dav.accountName.length > 0 && mainContentPane.width >= 640
                            Layout.preferredHeight: 22
                            Layout.preferredWidth: accountLabel.implicitWidth + 14
                            radius: 6
                            color: webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.14 : 0.08)
                            Label {
                                id: accountLabel
                                anchors.centerIn: parent
                                text: webDavRoot.t("webdav.accountPrefix") + " · " + dav.accountName
                                color: webDavRoot.accentColor
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                        }
                    }

                    TextField {
                        id: pathEditField
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        visible: webDavRoot.pathEditActive
                        placeholderText: webDavRoot.t("webdav.pathPlaceholder")
                        color: webDavRoot.theme.text
                        placeholderTextColor: webDavRoot.theme.subtle
                        font.pixelSize: 13
                        selectByMouse: true
                        background: Item {}
                        Keys.onEscapePressed: webDavRoot.pathEditActive = false
                        onAccepted: {
                            webDavRoot.captureCurrentViewport()
                            if (dav.navigateToPath(text)) {
                                webDavRoot.pathEditActive = false
                            }
                        }
                        onActiveFocusChanged: {
                            if (!activeFocus) webDavRoot.pathEditActive = false
                        }
                    }
                }
            }

            // ---------- Row 2: Action Toolbar (All / Video / Audio) ----------
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: !webDavRoot.isNonBrowseSection

                // Search current directory
                Rectangle {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 150
                    Layout.maximumWidth: 320
                    Layout.preferredHeight: 34
                    radius: 9
                    color: webDavRoot.theme.input
                    border.color: searchField.activeFocus ? webDavRoot.accentColor : webDavRoot.theme.border

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 6
                        spacing: 6

                        DavGlyph {
                            Layout.preferredWidth: 15
                            Layout.preferredHeight: 15
                            source: "qrc:/app/icons/glyphs/webdav-search.svg"
                            iconColor: webDavRoot.theme.muted
                        }

                        TextField {
                            id: searchField
                            objectName: "webDavSearchField"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            placeholderText: webDavRoot.t("webdav.searchPlaceholder")
                            color: webDavRoot.theme.text
                            placeholderTextColor: webDavRoot.theme.subtle
                            font.pixelSize: 13
                            selectByMouse: true
                            text: dav.searchQuery
                            background: Item {}
                            onTextEdited: dav.setSearchQuery(text)
                            Keys.onEscapePressed: {
                                if (text.length > 0) {
                                    dav.clearSearch()
                                } else {
                                    focus = false
                                }
                            }
                        }

                        Button {
                            visible: dav.searchQuery.length > 0
                            implicitWidth: 22
                            implicitHeight: 22
                            padding: 0
                            hoverEnabled: true
                            text: "×"
                            ToolTip.visible: hovered
                            ToolTip.text: webDavRoot.t("webdav.clearSearch")
                            background: Rectangle {
                                radius: 11
                                color: parent.hovered ? webDavRoot.theme.elevatedHover : "transparent"
                            }
                            contentItem: Label {
                                text: "×"
                                color: webDavRoot.theme.muted
                                font.pixelSize: 14
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: dav.clearSearch()
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                // Sort menu button
                DavActionButton {
                    id: sortMenuBtn
                    objectName: "webDavSortButton"
                    text: webDavRoot.t("webdav.sort") + (dav.sortAscending ? " ↑" : " ↓")
                    tooltipText: webDavRoot.t("webdav.sort")
                    onClicked: sortMenu.popup(sortMenuBtn, 0, sortMenuBtn.height + 6)

                    DavMenu {
                        id: sortMenu
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: dav.sortField === "name"
                            text: webDavRoot.t("webdav.sortName")
                            onTriggered: dav.toggleSortField("name")
                        }
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: dav.sortField === "modified"
                            text: webDavRoot.t("webdav.sortModified")
                            onTriggered: dav.toggleSortField("modified")
                        }
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: dav.sortField === "size"
                            text: webDavRoot.t("webdav.sortSize")
                            onTriggered: dav.toggleSortField("size")
                        }
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: dav.sortField === "type"
                            text: webDavRoot.t("webdav.sortType")
                            onTriggered: dav.toggleSortField("type")
                        }
                        DavMenuSeparator {}
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: dav.sortAscending
                            text: webDavRoot.t("webdav.sortAsc")
                            onTriggered: dav.setSort(dav.sortField, true)
                        }
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: !dav.sortAscending
                            text: webDavRoot.t("webdav.sortDesc")
                            onTriggered: dav.setSort(dav.sortField, false)
                        }
                        DavMenuSeparator {}
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: !webDavRoot.compactRows
                            text: webDavRoot.t("webdav.densityStandard")
                            onTriggered: dav.setRowDensity("standard")
                        }
                        DavMenuItem {
                            showCheckColumn: true
                            checkedMark: webDavRoot.compactRows
                            text: webDavRoot.t("webdav.densityCompact")
                            onTriggered: dav.setRowDensity("compact")
                        }
                    }
                }

                // List / Grid switcher (independent per service + section, visible on All & Video)
                Rectangle {
                    visible: dav.section === "all" || dav.section === "video"
                    Layout.preferredWidth: 74
                    Layout.preferredHeight: 34
                    radius: 9
                    color: webDavRoot.theme.elevated
                    border.color: webDavRoot.theme.border

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 2

                        Button {
                            id: listLayoutBtn
                            objectName: "webDavLayoutListBtn"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            hoverEnabled: true
                            ToolTip.visible: hovered
                            ToolTip.text: webDavRoot.t("webdav.layoutList")
                            Accessible.name: webDavRoot.t("webdav.layoutList")
                            onClicked: webDavRoot.requestLayoutSwitch("list")
                            background: Rectangle {
                                radius: 6
                                color: webDavRoot.displayedLayout === "list"
                                    ? webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.28 : 0.16)
                                    : (listLayoutBtn.hovered ? webDavRoot.theme.elevatedHover : "transparent")
                            }
                            contentItem: DavGlyph {
                                anchors.centerIn: parent
                                width: 16; height: 16
                                source: "qrc:/app/icons/glyphs/webdav-list.svg"
                                iconColor: webDavRoot.displayedLayout === "list" ? webDavRoot.accentColor : webDavRoot.theme.muted
                            }
                        }

                        Button {
                            id: gridLayoutBtn
                            objectName: "webDavLayoutGridBtn"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            hoverEnabled: true
                            ToolTip.visible: hovered
                            ToolTip.text: webDavRoot.t("webdav.layoutGrid")
                            Accessible.name: webDavRoot.t("webdav.layoutGrid")
                            onClicked: webDavRoot.requestLayoutSwitch("grid")
                            background: Rectangle {
                                radius: 6
                                color: webDavRoot.displayedLayout === "grid"
                                    ? webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.28 : 0.16)
                                    : (gridLayoutBtn.hovered ? webDavRoot.theme.elevatedHover : "transparent")
                            }
                            contentItem: DavGlyph {
                                anchors.centerIn: parent
                                width: 16; height: 16
                                source: "qrc:/app/icons/glyphs/webdav-grid.svg"
                                iconColor: webDavRoot.displayedLayout === "grid" ? webDavRoot.accentColor : webDavRoot.theme.muted
                            }
                        }
                    }
                }

                // Refresh button (spins while refreshing)
                DavActionButton {
                    objectName: "webDavRefreshButton"
                    implicitWidth: 34
                    iconSource: "qrc:/app/icons/glyphs/refresh.svg"
                    spinIcon: dav.refreshing
                    tooltipText: webDavRoot.t("action.refresh")
                    onClicked: vm.refreshWebDavDirectory()
                }

                // Upload menu button
                DavActionButton {
                    id: uploadMenuBtn
                    objectName: "webDavUploadButton"
                    primary: true
                    iconSource: "qrc:/app/icons/glyphs/webdav-upload.svg"
                    text: webDavRoot.wideToolbar ? (webDavRoot.t("webdav.uploadMenu") + " ▾") : ""
                    tooltipText: webDavRoot.t("webdav.uploadMenu")
                    enabled: !dav.directoryLoading && !vm.webDavUploadPreparing
                    onClicked: uploadMenu.popup(uploadMenuBtn, 0, uploadMenuBtn.height + 6)

                    DavMenu {
                        id: uploadMenu
                        DavMenuItem {
                            glyphSource: "qrc:/app/icons/glyphs/webdav-file.svg"
                            text: webDavRoot.t("webdav.uploadFiles")
                            onTriggered: vm.chooseWebDavUploadFiles()
                        }
                        DavMenuItem {
                            glyphSource: "qrc:/app/icons/glyphs/webdav-folder.svg"
                            glyphTint: webDavRoot.categoryColor("folder")
                            text: webDavRoot.t("webdav.uploadFolder")
                            onTriggered: vm.chooseWebDavUploadFolder()
                        }
                    }
                }

                // New folder (directly visible on wide windows)
                DavActionButton {
                    visible: webDavRoot.wideToolbar
                    iconSource: "qrc:/app/icons/glyphs/plus.svg"
                    text: vm.webDavCreatingFolder
                        ? webDavRoot.t("webdav.creatingFolder") : webDavRoot.t("webdav.newFolder")
                    enabled: !dav.directoryLoading && !vm.webDavUploadPreparing
                        && !vm.webDavCreatingFolder
                    onClicked: webDavRoot.openNewFolderDialog()
                }

                BusyIndicator {
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                    visible: vm.webDavUploadPreparing || vm.webDavCreatingFolder
                    running: visible
                }

                // More actions menu (TSSL restore, narrow new folder, density)
                DavActionButton {
                    id: moreMenuBtn
                    implicitWidth: 34
                    iconSource: "qrc:/app/icons/glyphs/ellipsis.svg"
                    tooltipText: webDavRoot.t("webdav.moreActions")
                    onClicked: moreMenu.popup(moreMenuBtn, -156, moreMenuBtn.height + 6)

                    DavMenu {
                        id: moreMenu
                        DavMenuItem {
                            visible: !webDavRoot.wideToolbar
                            glyphSource: "qrc:/app/icons/glyphs/plus.svg"
                            text: webDavRoot.t("webdav.newFolder")
                            enabled: !dav.directoryLoading && !vm.webDavUploadPreparing
                                && !vm.webDavCreatingFolder
                            onTriggered: webDavRoot.openNewFolderDialog()
                        }
                        DavMenuItem {
                            glyphSource: "qrc:/app/icons/glyphs/pencil.svg"
                            text: webDavRoot.t("webdav.editPath")
                            onTriggered: {
                                webDavRoot.pathEditActive = true
                                pathEditField.text = dav.currentPath
                                pathEditField.forceActiveFocus()
                                pathEditField.selectAll()
                            }
                        }
                        DavMenuSeparator {}
                        DavMenuItem {
                            glyphSource: "qrc:/app/icons/glyphs/webdav-encrypted.svg"
                            glyphTint: webDavRoot.categoryColor("encrypted")
                            text: webDavRoot.t("webdav.tsslRestore")
                            onTriggered: vm.restoreTssl()
                        }
                    }
                }
            }

            // Favorites / Recent header bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: webDavRoot.isShortcutSection

                Label {
                    Layout.fillWidth: true
                    text: dav.section === "favorites"
                        ? webDavRoot.t("webdav.sectionFavorites")
                        : webDavRoot.t("webdav.sectionRecent")
                    color: webDavRoot.theme.text
                    font.pixelSize: 20
                    font.bold: true
                }

                DavActionButton {
                    visible: dav.section === "recent" && dav.recentVisits.length > 0
                    text: webDavRoot.t("webdav.clearRecent")
                    onClicked: dav.clearRecentVisits()
                }
            }

            // Transfers header bar (inline inside WebDAV sidebar)
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: webDavRoot.isTransfersSection

                DavActionButton {
                    visible: vm.selectedTransferGroupId.length > 0
                    implicitWidth: 32
                    implicitHeight: 32
                    text: "\u2039"
                    tooltipText: webDavRoot.t("transfers.title")
                    onClicked: vm.closeTransferGroup()
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: vm.selectedTransferGroupId.length > 0
                            ? vm.selectedTransferGroupTitle
                            : webDavRoot.t("transfers.title")
                        color: webDavRoot.theme.text
                        font.pixelSize: 20
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: vm.selectedTransferGroupId.length > 0
                            ? webDavRoot.t("transfers.detailsSubtitle")
                            : webDavRoot.t("transfers.subtitle")
                        color: webDavRoot.theme.muted
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }

                DavActionButton {
                    visible: vm.selectedTransferGroupId.length === 0
                        && vm.completedTransferCount + vm.failedTransferCount > 0
                    text: webDavRoot.t("transfers.clearFinished")
                    onClicked: vm.clearFinishedTransfers()
                }
            }

            // Inline TSSL status or copy feedback banner
            Rectangle {
                visible: vm.webDavTsslStatus.length > 0 || webDavRoot.copiedBadgeText.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                radius: 8
                color: webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.16 : 0.09)
                border.color: webDavRoot.withAlpha(webDavRoot.accentColor, 0.35)
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    text: webDavRoot.copiedBadgeText.length > 0
                        ? webDavRoot.copiedBadgeText : vm.webDavTsslStatus
                    color: webDavRoot.accentColor
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
            }

            // ---------- Row 3: Main Content Area ----------
            Item {
                id: contentSurface
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                // Subtle top indeterminate loading progress bar (never blocks sidebar/breadcrumbs)
                Rectangle {
                    id: topProgressTrack
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 3
                    radius: 1.5
                    z: 30
                    clip: true
                    visible: (!webDavRoot.isNonBrowseSection && (dav.directoryLoading || dav.refreshing))
                        || webDavRoot.viewSwitching
                        || dav.playbackPreparing
                    color: webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.16 : 0.12)

                    Rectangle {
                        id: topProgressBar
                        height: parent.height
                        width: Math.max(84, parent.width * 0.28)
                        radius: 1.5
                        color: webDavRoot.accentColor
                        SequentialAnimation on x {
                            running: topProgressTrack.visible
                            loops: Animation.Infinite
                            NumberAnimation {
                                from: -topProgressBar.width
                                to: topProgressTrack.width
                                duration: 1050
                                easing.type: Easing.InOutQuad
                            }
                        }
                    }
                }

                Item {
                    id: contentViewsLayer
                    anchors.fill: parent
                    enabled: webDavRoot.isNonBrowseSection || !dav.directoryLoading
                    transform: Translate { id: contentSlideTransform }

                // 1) Initial load skeleton (sidebar & breadcrumbs stay interactive!)
                Column {
                    anchors.fill: parent
                    anchors.topMargin: 6
                    spacing: 10
                    visible: !webDavRoot.isNonBrowseSection && dav.directoryLoading && !dav.hasLoadedOnce

                    SequentialAnimation on opacity {
                        running: !webDavRoot.isNonBrowseSection && dav.directoryLoading && !dav.hasLoadedOnce
                        loops: Animation.Infinite
                        NumberAnimation { from: 0.95; to: 0.48; duration: 750; easing.type: Easing.InOutSine }
                        NumberAnimation { from: 0.48; to: 0.95; duration: 750; easing.type: Easing.InOutSine }
                    }

                    Repeater {
                        model: 8
                        delegate: Rectangle {
                            required property int index
                            width: parent.width
                            height: 48
                            radius: 10
                            color: webDavRoot.theme.elevated
                            opacity: 0.55 + 0.25 * Math.sin(index)
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 12
                                Rectangle {
                                    Layout.preferredWidth: 24
                                    Layout.preferredHeight: 24
                                    radius: 6
                                    color: webDavRoot.withAlpha(webDavRoot.theme.text, 0.08)
                                }
                                Rectangle {
                                    Layout.preferredWidth: Math.min(340, 140 + (index * 37) % 180)
                                    Layout.preferredHeight: 12
                                    radius: 6
                                    color: webDavRoot.withAlpha(webDavRoot.theme.text, 0.10)
                                }
                                Item { Layout.fillWidth: true }
                                Rectangle {
                                    Layout.preferredWidth: 72
                                    Layout.preferredHeight: 10
                                    radius: 5
                                    color: webDavRoot.withAlpha(webDavRoot.theme.text, 0.07)
                                }
                            }
                        }
                    }
                }

                // 2) Directory error state with Retry & Back
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 420)
                    spacing: 12
                    visible: !webDavRoot.isNonBrowseSection && !dav.directoryLoading && !dav.refreshing
                        && dav.directoryError.length > 0 && dav.items.count === 0

                    Label {
                        Layout.fillWidth: true
                        text: dav.directoryError
                        color: webDavRoot.theme.text
                        font.pixelSize: 15
                        font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 10
                        DavActionButton {
                            primary: true
                            iconSource: "qrc:/app/icons/glyphs/refresh.svg"
                            text: webDavRoot.t("webdav.retry")
                            onClicked: dav.retryDirectoryLoad()
                        }
                        DavActionButton {
                            visible: dav.canGoBack
                            text: webDavRoot.t("webdav.goBack")
                            onClicked: dav.goBack()
                        }
                    }
                }

                // 3) Favorites / Recent Visits list (Stage 4)
                ListView {
                    id: shortcutsListView
                    anchors.fill: parent
                    visible: webDavRoot.isShortcutSection
                    clip: true
                    spacing: 6
                    boundsBehavior: Flickable.StopAtBounds
                    bottomMargin: vm.webDavAudioPlaybackActive ? 116 : 16
                    model: dav.section === "favorites" ? dav.favorites : dav.recentVisits
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: shortcutRow
                        required property var modelData
                        width: shortcutsListView.width - 10
                        height: 56
                        radius: 10
                        color: shortcutHover.containsMouse ? webDavRoot.theme.elevatedHover : webDavRoot.theme.elevated
                        border.color: shortcutHover.containsMouse
                            ? webDavRoot.withAlpha(webDavRoot.accentColor, 0.45) : webDavRoot.theme.border

                        MouseArea {
                            id: shortcutHover
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: dav.openShortcut(shortcutRow.modelData.canonicalUrl,
                                                        shortcutRow.modelData.directory)
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            spacing: 12

                            Rectangle {
                                Layout.preferredWidth: 34
                                Layout.preferredHeight: 34
                                radius: 9
                                color: webDavRoot.withAlpha(webDavRoot.categoryColor(shortcutRow.modelData.category),
                                    webDavRoot.darkTheme ? 0.18 : 0.12)
                                DavGlyph {
                                    anchors.centerIn: parent
                                    width: 18; height: 18
                                    source: webDavRoot.categoryIcon(shortcutRow.modelData.category)
                                    iconColor: webDavRoot.categoryColor(shortcutRow.modelData.category)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    text: shortcutRow.modelData.name
                                    color: webDavRoot.theme.text
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                    elide: Text.ElideMiddle
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: shortcutRow.modelData.relativePath
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 12
                                    elide: Text.ElideMiddle
                                }
                            }

                            DavActionButton {
                                implicitWidth: 30
                                implicitHeight: 30
                                iconSource: "qrc:/app/icons/glyphs/x.svg"
                                tooltipText: webDavRoot.t("webdav.removeEntry")
                                onClicked: {
                                    if (dav.section === "favorites") {
                                        dav.removeFavoriteByUrl(shortcutRow.modelData.canonicalUrl)
                                    } else {
                                        dav.removeRecentVisitByUrl(shortcutRow.modelData.canonicalUrl)
                                    }
                                }
                            }
                        }
                    }
                }

                // 4) List View (All Files / Video List Mode)
                ColumnLayout {
                    id: listContainer
                    anchors.fill: parent
                    spacing: 4
                    readonly property int colModifiedWidth: 140
                    readonly property int colSizeWidth: 88
                    readonly property int colTypeWidth: 88
                    readonly property int colActionsWidth: 114
                    visible: !webDavRoot.isNonBrowseSection
                        && !(dav.directoryLoading && !dav.hasLoadedOnce)
                        && (dav.section === "all" || dav.section === "video")
                        && dav.viewLayout === "list"
                        && dav.items.count > 0

                    // Column headers
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        Layout.leftMargin: 12
                        Layout.rightMargin: 18
                        spacing: 12

                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: webDavRoot.t("webdav.colName")
                                + (dav.sortField === "name" ? (dav.sortAscending ? " ↑" : " ↓") : "")
                            color: dav.sortField === "name" ? webDavRoot.accentColor : webDavRoot.theme.muted
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dav.toggleSortField("name")
                            }
                        }
                        Label {
                            visible: webDavRoot.showModifiedColumn
                            Layout.fillWidth: false
                            Layout.preferredWidth: listContainer.colModifiedWidth
                            Layout.minimumWidth: listContainer.colModifiedWidth
                            Layout.maximumWidth: listContainer.colModifiedWidth
                            text: webDavRoot.t("webdav.colModified")
                                + (dav.sortField === "modified" ? (dav.sortAscending ? " ↑" : " ↓") : "")
                            color: dav.sortField === "modified" ? webDavRoot.accentColor : webDavRoot.theme.muted
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dav.toggleSortField("modified")
                            }
                        }
                        Label {
                            visible: webDavRoot.showSizeColumn
                            Layout.fillWidth: false
                            Layout.preferredWidth: listContainer.colSizeWidth
                            Layout.minimumWidth: listContainer.colSizeWidth
                            Layout.maximumWidth: listContainer.colSizeWidth
                            horizontalAlignment: Text.AlignRight
                            text: webDavRoot.t("webdav.colSize")
                                + (dav.sortField === "size" ? (dav.sortAscending ? " ↑" : " ↓") : "")
                            color: dav.sortField === "size" ? webDavRoot.accentColor : webDavRoot.theme.muted
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dav.toggleSortField("size")
                            }
                        }
                        Label {
                            visible: webDavRoot.showTypeColumn
                            Layout.fillWidth: false
                            Layout.preferredWidth: listContainer.colTypeWidth
                            Layout.minimumWidth: listContainer.colTypeWidth
                            Layout.maximumWidth: listContainer.colTypeWidth
                            text: webDavRoot.t("webdav.colType")
                                + (dav.sortField === "type" ? (dav.sortAscending ? " ↑" : " ↓") : "")
                            color: dav.sortField === "type" ? webDavRoot.accentColor : webDavRoot.theme.muted
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dav.toggleSortField("type")
                            }
                        }
                        Label {
                            Layout.fillWidth: false
                            Layout.preferredWidth: listContainer.colActionsWidth
                            Layout.minimumWidth: listContainer.colActionsWidth
                            Layout.maximumWidth: listContainer.colActionsWidth
                            horizontalAlignment: Text.AlignRight
                            text: webDavRoot.t("webdav.colActions")
                            color: webDavRoot.theme.muted
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: webDavRoot.theme.border
                    }

                    ListView {
                        id: fileListView
                        objectName: "webDavFileListView"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 3
                        cacheBuffer: 500
                        reuseItems: true
                        pixelAligned: true
                        boundsBehavior: Flickable.StopAtBounds
                        bottomMargin: vm.webDavAudioPlaybackActive ? 116 : 16
                        model: (!webDavRoot.isNonBrowseSection
                            && (dav.section === "all" || dav.section === "video")
                            && dav.viewLayout === "list") ? dav.items : null
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            id: listRow
                            readonly property bool showIdChip: model.encryptedHls
                                && vm.webDavShowM3u8sIdentifier
                                && (model.m3u8sMetadataPending || model.identifierPreview.length > 0)
                            readonly property bool showStorageSubline: model.encryptedHls
                                && vm.webDavShowM3u8sSourceFileName
                                && model.sourceFileName.length > 0
                            readonly property bool hasSubline: showIdChip || showStorageSubline
                                || (model.playable && model.resumePosition > 0 && !model.completed)
                                || (model.playable && webDavRoot.mediaSummary(model.videoWidth, model.videoHeight,
                                    model.videoCodec, model.audioCodec, model.hdr).length > 0)
                            readonly property bool isCurrentAudio: model.audioPlayable
                                && model.canonicalUrl === dav.currentPlayingAudioUrl
                            readonly property bool isPreparingPlayback: dav.playbackPreparing
                                && model.canonicalUrl === dav.preparingPlaybackUrl
                            readonly property bool actionsVisible: rowHover.hovered || rowMouse.containsMouse
                                || favRowBtn.hovered || dlRowBtn.hovered
                                || detailRowBtn.hovered || moreRowBtn.hovered
                                || favRowBtn.activeFocus || dlRowBtn.activeFocus
                                || detailRowBtn.activeFocus || moreRowBtn.activeFocus

                            HoverHandler { id: rowHover }

                            width: fileListView.width - 10
                            height: (webDavRoot.compactRows ? 44 : 54) + (hasSubline ? 18 : 0)
                            radius: 9
                            color: (isCurrentAudio || isPreparingPlayback)
                                ? webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.18 : 0.10)
                                : rowMouse.containsMouse
                                    ? webDavRoot.theme.elevatedHover
                                    : (index % 2 === 1 ? webDavRoot.withAlpha(webDavRoot.theme.text, webDavRoot.darkTheme ? 0.025 : 0.02) : "transparent")
                            border.color: (isCurrentAudio || isPreparingPlayback)
                                ? webDavRoot.withAlpha(webDavRoot.accentColor, 0.55)
                                : "transparent"

                            Component.onCompleted: {
                                if (model.encryptedHls) dav.requestPreviewByUrl(model.canonicalUrl)
                                if (model.playable) dav.requestMediaProbeByUrl(model.canonicalUrl)
                            }
                            ListView.onReused: {
                                if (model.encryptedHls) dav.requestPreviewByUrl(model.canonicalUrl)
                                if (model.playable) dav.requestMediaProbeByUrl(model.canonicalUrl)
                            }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: function(mouse) {
                                    if (mouse.button === Qt.RightButton) {
                                        webDavRoot.openContextMenuFor({
                                            canonicalUrl: model.canonicalUrl,
                                            name: model.name,
                                            displayTitle: model.displayTitle,
                                            directory: model.directory,
                                            playable: model.playable,
                                            audioPlayable: model.audioPlayable,
                                            encryptedHls: model.encryptedHls,
                                            identifierPreview: model.identifierPreview,
                                            favorite: model.favorite
                                        }, listRow)
                                        return
                                    }
                                    webDavRoot.captureCurrentViewport()
                                    dav.openItemByUrl(model.canonicalUrl)
                                }
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 8
                                spacing: 12

                                // Category icon + Name cell (strictly fills remaining width)
                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 10

                                    // Category icon badge
                                    Rectangle {
                                        Layout.fillWidth: false
                                        Layout.preferredWidth: webDavRoot.compactRows ? 28 : 32
                                        Layout.minimumWidth: Layout.preferredWidth
                                        Layout.maximumWidth: Layout.preferredWidth
                                        Layout.preferredHeight: webDavRoot.compactRows ? 28 : 32
                                        radius: 8
                                        color: webDavRoot.withAlpha(webDavRoot.categoryColor(model.category),
                                            webDavRoot.darkTheme ? 0.16 : 0.11)
                                        DavGlyph {
                                            visible: !listRow.isPreparingPlayback
                                            anchors.centerIn: parent
                                            width: webDavRoot.compactRows ? 16 : 18
                                            height: webDavRoot.compactRows ? 16 : 18
                                            source: webDavRoot.categoryIcon(model.category)
                                            iconColor: webDavRoot.categoryColor(model.category)
                                        }
                                        BusyIndicator {
                                            visible: listRow.isPreparingPlayback
                                            running: visible
                                            anchors.centerIn: parent
                                            width: webDavRoot.compactRows ? 18 : 20
                                            height: webDavRoot.compactRows ? 18 : 20
                                        }
                                    }

                                    // Name + optional M3U8SP / resume metadata subline
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: model.displayTitle
                                        color: listRow.isCurrentAudio ? webDavRoot.accentColor : webDavRoot.theme.text
                                        font.pixelSize: webDavRoot.compactRows ? 13 : 14
                                        font.weight: model.directory || listRow.isCurrentAudio ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideMiddle
                                        ToolTip.visible: rowMouse.containsMouse && truncated
                                        ToolTip.text: model.displayTitle
                                    }

                                    RowLayout {
                                        visible: listRow.hasSubline
                                        Layout.fillWidth: true
                                        spacing: 6

                                        // Encrypted identifier pill with copy action
                                        Rectangle {
                                            visible: listRow.showIdChip
                                            Layout.preferredHeight: 18
                                            Layout.preferredWidth: idChipRow.implicitWidth + 10
                                            radius: 5
                                            color: webDavRoot.withAlpha(webDavRoot.categoryColor("encrypted"),
                                                webDavRoot.darkTheme ? 0.18 : 0.11)
                                            RowLayout {
                                                id: idChipRow
                                                anchors.centerIn: parent
                                                spacing: 4
                                                Label {
                                                    text: model.m3u8sMetadataPending ? "…" : model.identifierPreview
                                                    color: webDavRoot.categoryColor("encrypted")
                                                    font.family: "monospace"
                                                    font.pixelSize: 11
                                                }
                                                DavGlyph {
                                                    visible: !model.m3u8sMetadataPending && model.identifierPreview.length > 0
                                                    Layout.preferredWidth: 11
                                                    Layout.preferredHeight: 11
                                                    source: "qrc:/app/icons/glyphs/copy.svg"
                                                    iconColor: webDavRoot.categoryColor("encrypted")
                                                }
                                            }
                                            MouseArea {
                                                anchors.fill: parent
                                                enabled: !model.m3u8sMetadataPending && model.identifierPreview.length > 0
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: webDavRoot.triggerCopyToast(model.identifierPreview)
                                            }
                                        }

                                        // Resume progress tag for videos
                                        Label {
                                            visible: model.playable && model.resumePosition > 0 && !model.completed
                                            text: webDavRoot.formatTime(model.resumePosition)
                                                + (model.knownDuration > 0 ? " / " + webDavRoot.formatTime(model.knownDuration) : "")
                                            color: webDavRoot.accentColor
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                        }

                                        Label {
                                            visible: model.playable && webDavRoot.mediaSummary(model.videoWidth, model.videoHeight,
                                                model.videoCodec, model.audioCodec, model.hdr).length > 0
                                            text: webDavRoot.mediaSummary(model.videoWidth, model.videoHeight,
                                                model.videoCodec, model.audioCodec, model.hdr)
                                            color: webDavRoot.theme.subtle
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            visible: listRow.showStorageSubline
                                            Layout.fillWidth: true
                                            text: model.name
                                            color: webDavRoot.theme.subtle
                                            font.pixelSize: 11
                                            elide: Text.ElideMiddle
                                        }
                                    }
                                }
                                }

                                // Modified date column (strict fixed width matching header)
                                Label {
                                    visible: webDavRoot.showModifiedColumn
                                    Layout.fillWidth: false
                                    Layout.preferredWidth: listContainer.colModifiedWidth
                                    Layout.minimumWidth: listContainer.colModifiedWidth
                                    Layout.maximumWidth: listContainer.colModifiedWidth
                                    text: webDavRoot.formatModified(model.lastModifiedEpoch)
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }

                                // Size column (strict fixed width matching header)
                                Label {
                                    visible: webDavRoot.showSizeColumn
                                    Layout.fillWidth: false
                                    Layout.preferredWidth: listContainer.colSizeWidth
                                    Layout.minimumWidth: listContainer.colSizeWidth
                                    Layout.maximumWidth: listContainer.colSizeWidth
                                    horizontalAlignment: Text.AlignRight
                                    text: model.directory || model.bytes < 0 ? "—" : webDavRoot.formatBytes(model.bytes)
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 12
                                }

                                // Type column (strict fixed width matching header)
                                Label {
                                    visible: webDavRoot.showTypeColumn
                                    Layout.fillWidth: false
                                    Layout.preferredWidth: listContainer.colTypeWidth
                                    Layout.minimumWidth: listContainer.colTypeWidth
                                    Layout.maximumWidth: listContainer.colTypeWidth
                                    text: webDavRoot.categoryLabel(model.category, model.name)
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }

                                // Reserved fixed-width action bar so columns never shift on hover!
                                Item {
                                    Layout.fillWidth: false
                                    Layout.preferredWidth: listContainer.colActionsWidth
                                    Layout.minimumWidth: listContainer.colActionsWidth
                                    Layout.maximumWidth: listContainer.colActionsWidth
                                    Layout.fillHeight: true

                                    Row {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 2
                                        opacity: listRow.actionsVisible || model.favorite ? 1.0 : 0.0
                                        Behavior on opacity { enabled: webDavRoot.animate; NumberAnimation { duration: 110 } }

                                        DavActionButton {
                                            id: favRowBtn
                                            implicitWidth: 26; implicitHeight: 26; glyphSize: 14
                                            iconSource: "qrc:/app/icons/glyphs/webdav-star.svg"
                                            iconTint: model.favorite ? "#F59E0B" : webDavRoot.theme.muted
                                            tooltipText: model.favorite ? webDavRoot.t("webdav.unfavorite") : webDavRoot.t("webdav.favorite")
                                            onClicked: dav.toggleFavoriteByUrl(model.canonicalUrl)
                                        }
                                        DavActionButton {
                                            id: dlRowBtn
                                            visible: listRow.actionsVisible
                                            implicitWidth: 26; implicitHeight: 26; glyphSize: 14
                                            iconSource: "qrc:/app/icons/glyphs/webdav-download.svg"
                                            tooltipText: webDavRoot.t("action.download")
                                            onClicked: dav.downloadItemByUrl(model.canonicalUrl)
                                        }
                                        DavActionButton {
                                            id: detailRowBtn
                                            visible: listRow.actionsVisible
                                            implicitWidth: 26; implicitHeight: 26; glyphSize: 14
                                            iconSource: "qrc:/app/icons/glyphs/webdav-info.svg"
                                            tooltipText: webDavRoot.t("webdav.details")
                                            onClicked: dav.openDetailsByUrl(model.canonicalUrl)
                                        }
                                        DavActionButton {
                                            id: moreRowBtn
                                            visible: listRow.actionsVisible
                                            implicitWidth: 26; implicitHeight: 26; glyphSize: 14
                                            iconSource: "qrc:/app/icons/glyphs/ellipsis.svg"
                                            tooltipText: webDavRoot.t("webdav.moreActions")
                                            onClicked: webDavRoot.openContextMenuFor({
                                                canonicalUrl: model.canonicalUrl,
                                                name: model.name,
                                                displayTitle: model.displayTitle,
                                                directory: model.directory,
                                                playable: model.playable,
                                                audioPlayable: model.audioPlayable,
                                                encryptedHls: model.encryptedHls,
                                                identifierPreview: model.identifierPreview,
                                                favorite: model.favorite
                                            }, moreRowBtn)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // 5) Virtualized Grid View (Video / All Files Grid Mode, Stage 1 + Stage 2)
                GridView {
                    id: mediaGridView
                    objectName: "webDavMediaGridView"
                    anchors.fill: parent
                    visible: !webDavRoot.isNonBrowseSection
                        && !(dav.directoryLoading && !dav.hasLoadedOnce)
                        && (dav.section === "video" || dav.section === "all")
                        && dav.viewLayout === "grid"
                        && ((dav.section === "all" && dav.folders.count > 0) || dav.files.count > 0
                            || (dav.section === "video" && dav.continueWatching.length > 0))
                    clip: true
                    cacheBuffer: cellHeight * 3
                    reuseItems: true
                    pixelAligned: true
                    boundsBehavior: Flickable.StopAtBounds
                    bottomMargin: vm.webDavAudioPlaybackActive ? 116 : 20

                    readonly property real usableWidth: Math.max(220, width - 14)
                    readonly property int columns: Math.max(1, Math.floor(usableWidth / 248))
                    cellWidth: Math.floor(usableWidth / columns)
                    cellHeight: Math.round((cellWidth - 14) * 9 / 16) + 84
                    model: (!webDavRoot.isNonBrowseSection
                        && (dav.section === "video" || dav.section === "all")
                        && dav.viewLayout === "grid") ? dav.files : null
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    onOriginYChanged: {
                        if (webDavRoot.pendingGridScrollOffset >= 0) {
                            webDavRoot.applyScrollOffset(mediaGridView, webDavRoot.pendingGridScrollOffset)
                        }
                    }
                    onContentHeightChanged: {
                        if (webDavRoot.pendingGridScrollOffset >= 0) {
                            webDavRoot.applyScrollOffset(mediaGridView, webDavRoot.pendingGridScrollOffset)
                        }
                    }
                    onVisibleChanged: {
                        if (visible && !moving && !dragging) {
                            webDavRoot.scheduleViewportRestore(webDavRoot.pendingGridScrollOffset >= 0
                                ? webDavRoot.pendingGridScrollOffset : 0)
                        }
                    }
                    onMovementStarted: {
                        webDavRoot.pendingGridScrollOffset = -1
                        gridScrollSettleTimer.stop()
                    }

                    // Header holds Continue Watching rail + Folders strip (keeps GridView 100% virtualized!)
                    header: Column {
                        width: mediaGridView.usableWidth
                        spacing: 16
                        bottomPadding: dav.files.count > 0 ? 10 : 0

                        // Stage 2: Continue Watching row (Videos section only)
                        Column {
                            width: parent.width
                            spacing: 10
                            visible: dav.section === "video" && dav.continueWatching.length > 0
                                && dav.searchQuery.length === 0

                            Label {
                                text: webDavRoot.t("webdav.continueWatching")
                                color: webDavRoot.theme.text
                                font.pixelSize: 15
                                font.bold: true
                            }

                            ListView {
                                width: parent.width
                                height: 158
                                orientation: ListView.Horizontal
                                spacing: 12
                                clip: true
                                model: dav.continueWatching
                                delegate: Rectangle {
                                    id: cwCard
                                    required property var modelData
                                    readonly property bool isPreparingPlayback: dav.playbackPreparing
                                        && cwCard.modelData.canonicalUrl === dav.preparingPlaybackUrl
                                    width: 236
                                    height: 152
                                    radius: 12
                                    antialiasing: true
                                    color: cwMouse.containsMouse ? webDavRoot.theme.elevatedHover : webDavRoot.theme.elevated
                                    border.width: 0

                                    MouseArea {
                                        id: cwMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: dav.playContinueWatching(cwCard.modelData.canonicalUrl)
                                    }

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: 1
                                        spacing: 0

                                        DavRoundedCover {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 99
                                            topRadius: 11
                                            bottomRadius: 0
                                            accent: webDavRoot.accentColor
                                            imageUrl: cwCard.modelData.coverLocalUrl || ""
                                            glyphSource: cwCard.modelData.encryptedHls
                                                ? "qrc:/app/icons/glyphs/webdav-encrypted.svg"
                                                : "qrc:/app/icons/glyphs/webdav-video.svg"
                                            glyphSize: 22
                                            emblemMode: true

                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: 38; height: 38; radius: 19
                                                visible: cwCard.isPreparingPlayback || cwMouse.containsMouse || (cwCard.modelData.coverLocalUrl && cwCard.modelData.coverLocalUrl.length > 0)
                                                color: webDavRoot.withAlpha("#000000", (cwCard.isPreparingPlayback || cwMouse.containsMouse) ? 0.65 : 0.44)
                                                Label {
                                                    visible: !cwCard.isPreparingPlayback
                                                    anchors.centerIn: parent
                                                    anchors.horizontalCenterOffset: 2
                                                    text: "\u25B6"
                                                    color: "#ffffff"
                                                    font.pixelSize: 15
                                                }
                                                BusyIndicator {
                                                    visible: cwCard.isPreparingPlayback
                                                    running: visible
                                                    anchors.centerIn: parent
                                                    width: 22
                                                    height: 22
                                                }
                                            }
                                            // Bottom progress line
                                            Rectangle {
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.bottom: parent.bottom
                                                height: 3
                                                color: webDavRoot.withAlpha("#000000", 0.36)
                                                Rectangle {
                                                    height: parent.height
                                                    width: parent.width * Math.max(0.03, Math.min(1, cwCard.modelData.progressRatio || 0))
                                                    color: webDavRoot.accentColor
                                                }
                                            }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            Layout.margins: 8
                                            spacing: 2
                                            Label {
                                                Layout.fillWidth: true
                                                text: cwCard.modelData.title
                                                color: webDavRoot.theme.text
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: cwCard.modelData.remainingSeconds > 0
                                                    ? webDavRoot.t("webdav.remainingTime").arg(webDavRoot.formatTime(cwCard.modelData.remainingSeconds))
                                                    : webDavRoot.formatTime(cwCard.modelData.positionSeconds)
                                                color: webDavRoot.theme.muted
                                                font.pixelSize: 11
                                                elide: Text.ElideRight
                                            }
                                        }
                                    }

                                    // Crisp overlay border above rounded cover
                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 12
                                        antialiasing: true
                                        color: "transparent"
                                        border.width: cwCard.isPreparingPlayback ? 2 : 1
                                        border.color: cwCard.isPreparingPlayback
                                            ? webDavRoot.accentColor
                                            : cwMouse.containsMouse
                                                ? webDavRoot.withAlpha(webDavRoot.accentColor, 0.72)
                                                : webDavRoot.theme.border
                                        z: 10
                                    }
                                }
                            }
                        }

                        // Folders strip (only shown in All Files mode; Video mode shows videos only)
                        Column {
                            width: parent.width
                            spacing: 8
                            visible: dav.section === "all" && dav.folders.count > 0

                            Label {
                                text: webDavRoot.t("webdav.foldersHeading") + " · " + dav.folders.count
                                color: webDavRoot.theme.muted
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }

                            Flow {
                                width: parent.width
                                spacing: 10
                                Repeater {
                                    model: dav.folders
                                    delegate: Rectangle {
                                        id: folderChip
                                        width: Math.max(176, Math.min(240, Math.floor((mediaGridView.usableWidth - 20) / Math.max(1, Math.floor(mediaGridView.usableWidth / 210)))))
                                        height: 54
                                        radius: 11
                                        color: folderMouse.containsMouse ? webDavRoot.theme.elevatedHover : webDavRoot.theme.elevated
                                        border.color: folderMouse.containsMouse
                                            ? webDavRoot.withAlpha(webDavRoot.categoryColor("folder"), 0.65)
                                            : webDavRoot.theme.border

                                        MouseArea {
                                            id: folderMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                                            onClicked: function(mouse) {
                                                if (mouse.button === Qt.RightButton) {
                                                    webDavRoot.openContextMenuFor({
                                                        canonicalUrl: model.canonicalUrl,
                                                        name: model.name,
                                                        displayTitle: model.displayTitle,
                                                        directory: true,
                                                        playable: false,
                                                        audioPlayable: false,
                                                        encryptedHls: false,
                                                        identifierPreview: "",
                                                        favorite: model.favorite
                                                    }, folderChip)
                                                    return
                                                }
                                                webDavRoot.captureCurrentViewport()
                                                dav.openItemByUrl(model.canonicalUrl)
                                            }
                                        }

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            spacing: 10

                                            DavRoundedCover {
                                                Layout.preferredWidth: 36
                                                Layout.preferredHeight: 36
                                                topRadius: 8
                                                bottomRadius: 8
                                                accent: webDavRoot.categoryColor("folder")
                                                imageUrl: model.coverLocalUrl || ""
                                                glyphSource: "qrc:/app/icons/glyphs/webdav-folder.svg"
                                                glyphSize: 19
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: model.name
                                                color: webDavRoot.theme.text
                                                font.pixelSize: 13
                                                font.weight: Font.Medium
                                                elide: Text.ElideRight
                                                ToolTip.visible: folderMouse.containsMouse && truncated
                                                ToolTip.text: model.name
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Files / Videos heading
                        Label {
                            visible: dav.files.count > 0
                            text: (dav.section === "video"
                                ? webDavRoot.t("webdav.videosHeading")
                                : webDavRoot.t("webdav.sectionAll")) + " · " + dav.files.count
                            color: webDavRoot.theme.muted
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                    }

                    // Video / File 16:9 Card Delegate
                    delegate: Item {
                        width: mediaGridView.cellWidth
                        height: mediaGridView.cellHeight

                        Rectangle {
                            id: gridCard
                            anchors.fill: parent
                            anchors.rightMargin: 12
                            anchors.bottomMargin: 12
                            radius: 15
                            antialiasing: true
                            color: cardHover.hovered ? webDavRoot.theme.elevatedHover : webDavRoot.theme.elevated
                            border.width: 0
                            scale: cardHover.hovered && webDavRoot.animate ? 1.015 : 1.0
                            Behavior on scale { enabled: webDavRoot.animate; NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

                            readonly property color cardAccent: webDavRoot.categoryColor(model.category)
                            readonly property bool isPreparingPlayback: dav.playbackPreparing
                                && model.canonicalUrl === dav.preparingPlaybackUrl
                            readonly property real progressFraction: model.completed ? 1.0
                                : (model.knownDuration > 0 && model.resumePosition > 0
                                    ? Math.max(0.03, Math.min(1.0, model.resumePosition / model.knownDuration)) : 0.0)

                            Component.onCompleted: {
                                if (model.encryptedHls) dav.requestPreviewByUrl(model.canonicalUrl)
                                if (model.playable) dav.requestMediaProbeByUrl(model.canonicalUrl)
                                if (model.coverRemoteUrl.length > 0 && model.coverLocalUrl.length === 0) {
                                    dav.requestCoverForUrl(model.coverRemoteUrl)
                                }
                            }
                            GridView.onReused: {
                                if (model.encryptedHls) dav.requestPreviewByUrl(model.canonicalUrl)
                                if (model.playable) dav.requestMediaProbeByUrl(model.canonicalUrl)
                                if (model.coverRemoteUrl.length > 0 && model.coverLocalUrl.length === 0) {
                                    dav.requestCoverForUrl(model.coverRemoteUrl)
                                }
                            }

                            MouseArea {
                                id: cardMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onClicked: function(mouse) {
                                    if (mouse.button === Qt.RightButton) {
                                        webDavRoot.openContextMenuFor({
                                            canonicalUrl: model.canonicalUrl,
                                            name: model.name,
                                            displayTitle: model.displayTitle,
                                            directory: model.directory,
                                            playable: model.playable,
                                            audioPlayable: model.audioPlayable,
                                            encryptedHls: model.encryptedHls,
                                            identifierPreview: model.identifierPreview,
                                            favorite: model.favorite
                                        }, gridCard)
                                        return
                                    }
                                    webDavRoot.captureCurrentViewport()
                                    dav.openItemByUrl(model.canonicalUrl)
                                }
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 1
                                spacing: 0

                                // 16:9 Cover Surface (exact rounded top corners, zero overflow!)
                                DavRoundedCover {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    topRadius: 14
                                    bottomRadius: 0
                                    accent: gridCard.cardAccent
                                    imageUrl: model.coverLocalUrl || ""
                                    glyphSource: webDavRoot.categoryIcon(model.category)
                                    glyphSize: 26
                                    emblemMode: true

                                    // Play circle on hover or preparing spinner for playable videos
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 44; height: 44; radius: 22
                                        visible: gridCard.isPreparingPlayback || (model.playable && cardHover.hovered)
                                        color: webDavRoot.withAlpha("#000000", gridCard.isPreparingPlayback ? 0.70 : 0.58)
                                        border.color: gridCard.isPreparingPlayback
                                            ? webDavRoot.accentColor
                                            : webDavRoot.withAlpha("#ffffff", 0.45)
                                        Label {
                                            visible: !gridCard.isPreparingPlayback
                                            anchors.centerIn: parent
                                            anchors.horizontalCenterOffset: 2
                                            text: "\u25B6"
                                            color: "#ffffff"
                                            font.pixelSize: 17
                                        }
                                        BusyIndicator {
                                            visible: gridCard.isPreparingPlayback
                                            running: visible
                                            anchors.centerIn: parent
                                            width: 24
                                            height: 24
                                        }
                                    }

                                    // Top-left format / encrypted badge
                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.margins: 8
                                        height: 22
                                        width: badgeRow.implicitWidth + 12
                                        radius: 6
                                        color: webDavRoot.withAlpha("#0f172a", 0.72)
                                        RowLayout {
                                            id: badgeRow
                                            anchors.centerIn: parent
                                            spacing: 4
                                            DavGlyph {
                                                visible: model.encryptedHls
                                                Layout.preferredWidth: 12; Layout.preferredHeight: 12
                                                source: "qrc:/app/icons/glyphs/webdav-encrypted.svg"
                                                iconColor: "#FF9F0A"
                                            }
                                            Label {
                                                text: webDavRoot.fileExtensionBadge(model.name, model.category)
                                                color: "#ffffff"
                                                font.pixelSize: 10
                                                font.bold: true
                                            }
                                        }
                                    }

                                    // Top-right duration badge (when known from history)
                                    Rectangle {
                                        visible: (model.mediaDuration > 0 || model.knownDuration > 0)
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 8
                                        height: 22
                                        width: durLabel.implicitWidth + 10
                                        radius: 6
                                        color: webDavRoot.withAlpha("#0f172a", 0.72)
                                        Label {
                                            id: durLabel
                                            anchors.centerIn: parent
                                            text: webDavRoot.formatTime(model.mediaDuration > 0 ? model.mediaDuration : model.knownDuration)
                                            color: "#ffffff"
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                        }
                                    }

                                    // Bottom progress bar
                                    Rectangle {
                                        visible: gridCard.progressFraction > 0
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        height: 3.5
                                        color: webDavRoot.withAlpha("#000000", 0.42)
                                        Rectangle {
                                            height: parent.height
                                            width: parent.width * gridCard.progressFraction
                                            color: webDavRoot.accentColor
                                        }
                                    }
                                }

                                // Card footer (Title + Size + Encrypted Identifier + Actions)
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 72
                                    Layout.margins: 9
                                    spacing: 4

                                    Label {
                                        Layout.fillWidth: true
                                        text: model.displayTitle
                                        color: webDavRoot.theme.text
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideMiddle
                                        ToolTip.visible: cardMouse.containsMouse && truncated
                                        ToolTip.text: model.displayTitle
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Label {
                                            Layout.fillWidth: true
                                            text: ((model.bytes >= 0 ? webDavRoot.formatBytes(model.bytes) : "—")
                                                + (webDavRoot.mediaSummary(model.videoWidth, model.videoHeight,
                                                    model.videoCodec, model.audioCodec, model.hdr).length > 0
                                                    ? " · " + webDavRoot.mediaSummary(model.videoWidth, model.videoHeight,
                                                        model.videoCodec, model.audioCodec, model.hdr) : ""))
                                                + (model.encryptedHls && vm.webDavShowM3u8sIdentifier && model.identifierPreview.length > 0
                                                    ? " · " + model.identifierPreview : "")
                                            color: webDavRoot.theme.muted
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }

                                        DavActionButton {
                                            visible: cardHover.hovered || model.favorite
                                            implicitWidth: 24; implicitHeight: 24; glyphSize: 13
                                            iconSource: "qrc:/app/icons/glyphs/webdav-star.svg"
                                            iconTint: model.favorite ? "#F59E0B" : webDavRoot.theme.muted
                                            tooltipText: model.favorite ? webDavRoot.t("webdav.unfavorite") : webDavRoot.t("webdav.favorite")
                                            onClicked: dav.toggleFavoriteByUrl(model.canonicalUrl)
                                        }

                                        DavActionButton {
                                            visible: cardHover.hovered
                                            implicitWidth: 24; implicitHeight: 24; glyphSize: 13
                                            iconSource: "qrc:/app/icons/glyphs/webdav-info.svg"
                                            tooltipText: webDavRoot.t("webdav.details")
                                            onClicked: dav.openDetailsByUrl(model.canonicalUrl)
                                        }

                                        DavActionButton {
                                            visible: cardHover.hovered
                                            implicitWidth: 24; implicitHeight: 24; glyphSize: 13
                                            iconSource: "qrc:/app/icons/glyphs/webdav-download.svg"
                                            tooltipText: webDavRoot.t("action.download")
                                            onClicked: dav.downloadItemByUrl(model.canonicalUrl)
                                        }
                                    }
                                }
                            }
                            HoverHandler { id: cardHover }

                            // Crisp antialiased overlay border above the rounded cover
                            Rectangle {
                                anchors.fill: parent
                                radius: 15
                                antialiasing: true
                                color: "transparent"
                                border.width: gridCard.isPreparingPlayback ? 2 : 1
                                border.color: gridCard.isPreparingPlayback
                                    ? webDavRoot.accentColor
                                    : cardHover.hovered
                                        ? webDavRoot.withAlpha(webDavRoot.categoryColor(model.category), 0.72)
                                        : webDavRoot.theme.border
                                z: 10
                            }
                        }
                    }
                }

                // 6) Music Section (Stage 3: Browse-first, album header, audio files only, independent queue)
                ListView {
                    id: musicTrackList
                    objectName: "webDavMusicTrackList"
                    anchors.fill: parent
                    visible: !webDavRoot.isNonBrowseSection
                        && !(dav.directoryLoading && !dav.hasLoadedOnce)
                        && dav.section === "audio"
                        && dav.files.count > 0
                    clip: true
                    spacing: 4
                    cacheBuffer: 420
                    reuseItems: true
                    pixelAligned: true
                    boundsBehavior: Flickable.StopAtBounds
                    bottomMargin: vm.webDavAudioPlaybackActive ? 116 : 20
                    model: (!webDavRoot.isNonBrowseSection && dav.section === "audio") ? dav.files : null
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    onOriginYChanged: {
                        if (dav.pendingRestoreScrollY === 0 && !moving && !dragging) {
                            webDavRoot.applyScrollOffset(musicTrackList, 0)
                        }
                    }

                    header: Column {
                        width: Math.max(200, musicTrackList.width - 12)
                        spacing: 14
                        bottomPadding: 10

                        // Album / Music directory hero header
                        Rectangle {
                            visible: dav.files.count > 0
                            width: parent.width
                            height: 124
                            radius: 14
                            color: webDavRoot.theme.elevated
                            border.color: webDavRoot.theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 16

                                DavRoundedCover {
                                    Layout.preferredWidth: 96
                                    Layout.preferredHeight: 96
                                    topRadius: 12
                                    bottomRadius: 12
                                    accent: webDavRoot.categoryColor("audio")
                                    imageUrl: dav.directoryCoverLocalUrl
                                    glyphSource: "qrc:/app/icons/glyphs/webdav-audio.svg"
                                    glyphSize: 34
                                    emblemMode: true
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 5

                                    Label {
                                        Layout.fillWidth: true
                                        text: dav.directoryAlbumTitle
                                        color: webDavRoot.theme.text
                                        font.pixelSize: 19
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: (dav.directoryArtistName.length > 0 ? dav.directoryArtistName + " · " : "")
                                            + dav.files.count + " " + webDavRoot.t("webdav.tracksHeading")
                                        color: webDavRoot.theme.muted
                                        font.pixelSize: 13
                                        elide: Text.ElideRight
                                    }

                                    RowLayout {
                                        Layout.topMargin: 4
                                        spacing: 8
                                        DavActionButton {
                                            objectName: "webDavMusicPlayAllBtn"
                                            primary: true
                                            text: "\u25B6  " + webDavRoot.t("webdav.playAll")
                                            onClicked: dav.playAllAudio(false)
                                        }
                                        DavActionButton {
                                            objectName: "webDavMusicShuffleBtn"
                                            text: webDavRoot.t("webdav.shufflePlay")
                                            onClicked: dav.playAllAudio(true)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Track row delegate (highlights by stable canonicalUrl, never by row index!)
                    delegate: Rectangle {
                        id: trackRow
                        readonly property bool isPlaying: model.canonicalUrl === dav.currentPlayingAudioUrl
                        width: musicTrackList.width - 10
                        height: 58
                        radius: 10
                        color: isPlaying
                            ? webDavRoot.withAlpha(webDavRoot.categoryColor("audio"), webDavRoot.darkTheme ? 0.20 : 0.11)
                            : trackMouse.containsMouse ? webDavRoot.theme.elevatedHover : "transparent"
                        border.color: isPlaying
                            ? webDavRoot.withAlpha(webDavRoot.categoryColor("audio"), 0.55) : "transparent"

                        MouseArea {
                            id: trackMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    webDavRoot.openContextMenuFor({
                                        canonicalUrl: model.canonicalUrl,
                                        name: model.name,
                                        displayTitle: model.displayTitle,
                                        directory: false,
                                        playable: false,
                                        audioPlayable: true,
                                        encryptedHls: false,
                                        identifierPreview: "",
                                        favorite: model.favorite
                                    }, trackRow)
                                    return
                                }
                                dav.playAudioByUrl(model.canonicalUrl)
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            spacing: 12

                            Label {
                                Layout.preferredWidth: 28
                                horizontalAlignment: Text.AlignHCenter
                                text: trackRow.isPlaying ? "\u266B" : String(index + 1)
                                color: trackRow.isPlaying ? webDavRoot.categoryColor("audio") : webDavRoot.theme.muted
                                font.pixelSize: trackRow.isPlaying ? 16 : 13
                                font.bold: trackRow.isPlaying
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    text: model.audioTitle.length > 0 ? model.audioTitle : model.name
                                    color: trackRow.isPlaying ? webDavRoot.categoryColor("audio") : webDavRoot.theme.text
                                    font.pixelSize: 14
                                    font.weight: trackRow.isPlaying ? Font.DemiBold : Font.Medium
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: {
                                        var parts = []
                                        if (model.audioArtist.length > 0) parts.push(model.audioArtist)
                                        parts.push(webDavRoot.fileExtensionBadge(model.name, "audio"))
                                        if (model.bytes >= 0) parts.push(webDavRoot.formatBytes(model.bytes))
                                        return parts.join(" · ")
                                    }
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }

                            Label {
                                visible: model.knownDuration > 0
                                text: webDavRoot.formatTime(model.knownDuration)
                                color: webDavRoot.theme.muted
                                font.pixelSize: 12
                            }

                            DavActionButton {
                                visible: trackHover.hovered || model.favorite
                                implicitWidth: 26; implicitHeight: 26; glyphSize: 14
                                iconSource: "qrc:/app/icons/glyphs/webdav-star.svg"
                                iconTint: model.favorite ? "#F59E0B" : webDavRoot.theme.muted
                                onClicked: dav.toggleFavoriteByUrl(model.canonicalUrl)
                            }
                            DavActionButton {
                                visible: trackHover.hovered
                                implicitWidth: 26; implicitHeight: 26; glyphSize: 14
                                iconSource: "qrc:/app/icons/glyphs/webdav-download.svg"
                                tooltipText: webDavRoot.t("action.download")
                                onClicked: dav.downloadItemByUrl(model.canonicalUrl)
                            }
                            DavActionButton {
                                visible: trackHover.hovered
                                implicitWidth: 26; implicitHeight: 26; glyphSize: 14
                                iconSource: "qrc:/app/icons/glyphs/webdav-info.svg"
                                tooltipText: webDavRoot.t("webdav.details")
                                onClicked: dav.openDetailsByUrl(model.canonicalUrl)
                            }
                        }
                        HoverHandler { id: trackHover }
                    }
                }

                // 6.5) Inline Transfers Section (unified with WebDAV sidebar transitions)
                ColumnLayout {
                    id: inlineTransfersView
                    objectName: "webDavInlineTransfersView"
                    anchors.fill: parent
                    spacing: 12
                    visible: webDavRoot.isTransfersSection

                    readonly property bool showingDetails: vm.selectedTransferGroupId.length > 0
                    readonly property var visibleModel: showingDetails
                        ? vm.transferDetailTasks : vm.transferTasks

                    function filterLabel(filter) {
                        switch (filter) {
                        case "incomplete": return webDavRoot.t("transfers.filterIncomplete")
                        case "completed": return webDavRoot.t("transfers.filterCompleted")
                        case "failed": return webDavRoot.t("transfers.filterFailed")
                        case "canceled": return webDavRoot.t("transfers.filterCanceled")
                        default: return webDavRoot.t("transfers.filterAll")
                        }
                    }

                    // Summary strip
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 68
                        radius: 12
                        color: webDavRoot.theme.elevated
                        border.color: webDavRoot.theme.border

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 0

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: webDavRoot.t("transfers.pending")
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: String(vm.activeTransferCount)
                                    color: vm.activeTransferCount > 0 ? webDavRoot.accentColor : webDavRoot.theme.text
                                    font.pixelSize: 18
                                    font.bold: true
                                }
                            }

                            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 34; color: webDavRoot.theme.border }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: webDavRoot.t("transfers.completed")
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: String(vm.completedTransferCount)
                                    color: vm.completedTransferCount > 0 ? webDavRoot.theme.success : webDavRoot.theme.text
                                    font.pixelSize: 18
                                    font.bold: true
                                }
                            }

                            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 34; color: webDavRoot.theme.border }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: webDavRoot.t("transfers.failed")
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: String(vm.failedTransferCount)
                                    color: vm.failedTransferCount > 0 ? webDavRoot.theme.danger : webDavRoot.theme.text
                                    font.pixelSize: 18
                                    font.bold: true
                                }
                            }

                            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 34; color: webDavRoot.theme.border }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: webDavRoot.t("transfers.speed")
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: vm.transferUploadBytesPerSecond > 0 && vm.transferDownloadBytesPerSecond === 0
                                        ? "\u2191 " + webDavRoot.formatBytes(vm.transferUploadBytesPerSecond) + "/s"
                                        : "\u2193 " + webDavRoot.formatBytes(vm.transferDownloadBytesPerSecond) + "/s"
                                    color: (vm.transferDownloadBytesPerSecond > 0 || vm.transferUploadBytesPerSecond > 0)
                                        ? webDavRoot.accentColor : webDavRoot.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                            }

                            Rectangle {
                                visible: mainContentPane.width >= 680
                                Layout.preferredWidth: 1
                                Layout.preferredHeight: 34
                                color: webDavRoot.theme.border
                            }

                            ColumnLayout {
                                visible: mainContentPane.width >= 680
                                Layout.fillWidth: true
                                spacing: 2
                                readonly property bool showUploadRem: vm.transferHasActiveUploads && !vm.transferHasActiveDownloads
                                readonly property double remBytes: showUploadRem
                                    ? vm.transferRemainingUploadBytes : vm.transferRemainingBytes
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: parent.showUploadRem
                                        ? webDavRoot.t("transfers.remainingUpload")
                                        : webDavRoot.t("transfers.remainingDownload")
                                    color: webDavRoot.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: parent.remBytes >= 0
                                        ? webDavRoot.formatBytes(parent.remBytes)
                                        : webDavRoot.t("transfers.unknown")
                                    color: parent.remBytes > 0 ? webDavRoot.theme.warning : webDavRoot.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }

                    // Group detail status filter bar
                    Rectangle {
                        visible: inlineTransfersView.showingDetails
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        radius: 10
                        color: webDavRoot.theme.elevated
                        border.color: webDavRoot.theme.border

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 3
                            spacing: 3

                            Repeater {
                                model: ["all", "incomplete", "completed", "failed", "canceled"]
                                delegate: Button {
                                    id: transferFilterBtn
                                    required property string modelData
                                    readonly property bool selected: vm.transferDetailFilter === modelData
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    hoverEnabled: true
                                    text: inlineTransfersView.filterLabel(modelData)
                                    onClicked: vm.transferDetailFilter = modelData
                                    background: Rectangle {
                                        radius: 7
                                        color: transferFilterBtn.selected
                                            ? webDavRoot.withAlpha(webDavRoot.accentColor, webDavRoot.darkTheme ? 0.24 : 0.14)
                                            : transferFilterBtn.hovered ? webDavRoot.theme.elevatedHover : "transparent"
                                        Behavior on color { enabled: webDavRoot.animate; ColorAnimation { duration: 110 } }
                                    }
                                    contentItem: Label {
                                        text: transferFilterBtn.text
                                        color: transferFilterBtn.selected ? webDavRoot.accentColor : webDavRoot.theme.text
                                        font.pixelSize: 12
                                        font.weight: transferFilterBtn.selected ? Font.DemiBold : Font.Medium
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                    }

                    // Task list / Group detail list with horizontal slide
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        Component {
                            id: davTransferDelegateComp
                            Rectangle {
                                id: taskCard
                                property bool collapsingToZero: false
                                readonly property bool isGroup: model.isGroup
                                readonly property string taskStatus: model.status
                                readonly property string taskDirection: model.direction

                                function statusText() {
                                    switch (taskStatus) {
                                    case "queued": return webDavRoot.t("transfers.statusQueued")
                                    case "running":
                                        if (taskDirection === "upload") return webDavRoot.t("transfers.statusUploading")
                                        if (taskDirection === "mkdir") return webDavRoot.t("transfers.statusCreatingFolder")
                                        return webDavRoot.t("transfers.statusRunning")
                                    case "retrying": return webDavRoot.t("transfers.statusRetrying")
                                    case "paused": return webDavRoot.t("transfers.statusPaused")
                                    case "done": return webDavRoot.t("transfers.statusDone")
                                    case "failed": return webDavRoot.t("transfers.statusFailed")
                                    case "canceled": return webDavRoot.t("transfers.statusCanceled")
                                    default: return taskStatus
                                    }
                                }

                                function statusColor() {
                                    switch (taskStatus) {
                                    case "done": return webDavRoot.theme.success
                                    case "failed": return webDavRoot.theme.danger
                                    case "canceled": return webDavRoot.theme.subtle
                                    case "running": return webDavRoot.accentColor
                                    default: return webDavRoot.theme.warning
                                    }
                                }

                                function localizedDetail() {
                                    var text = model.detail || ""
                                    switch (text) {
                                    case "Waiting": return webDavRoot.t("transfers.detailWaiting")
                                    case "Running": return webDavRoot.t("transfers.detailRunning")
                                    case "Paused": return webDavRoot.t("transfers.detailPaused")
                                    case "Canceled": return webDavRoot.t("transfers.detailCanceled")
                                    default: break
                                    }
                                    var match = text.match(/^Retry attempt (\d+)\/(\d+)$/)
                                    if (match) return webDavRoot.t("transfers.retryAttempt").arg(match[1]).arg(match[2])
                                    match = text.match(/^Retrying in (\d+) s \(attempt (\d+)\/(\d+)\): ([\s\S]*)$/)
                                    if (match) return webDavRoot.t("transfers.retryingIn").arg(match[1]).arg(match[2]).arg(match[3]).arg(match[4])
                                    match = text.match(/^(\d+) \/ (\d+) files$/)
                                    if (match) return webDavRoot.t("transfers.filesProgress").arg(match[1]).arg(match[2])
                                    return text
                                }

                                function uploadStatusText() {
                                    if (taskStatus !== "running") return localizedDetail()
                                    if (model.bytesPerSecond > 0 && model.bytesRemaining > 0) {
                                        var finish = new Date(Date.now() + model.bytesRemaining / model.bytesPerSecond * 1000)
                                        return webDavRoot.t("transfers.finishAt").arg(Qt.formatTime(finish, "hh:mm"))
                                    }
                                    if (isGroup) {
                                        return model.completedFileCount + " / " + model.fileCount + " " + webDavRoot.t("transfers.files")
                                    }
                                    return webDavRoot.t("transfers.unknown")
                                }

                                width: ListView.view ? ListView.view.width - 8 : 0
                                implicitHeight: isGroup ? 132 : 106
                                height: collapsingToZero ? 0 : implicitHeight
                                clip: collapsingToZero
                                radius: 12
                                color: isGroup && taskGroupHover.hovered ? webDavRoot.theme.elevatedHover : webDavRoot.theme.elevated
                                border.color: isGroup && taskGroupHover.hovered ? webDavRoot.accentColor : webDavRoot.theme.border
                                Behavior on height { enabled: webDavRoot.animate; NumberAnimation { duration: 180; easing.type: Easing.InCubic } }
                                Behavior on color { enabled: webDavRoot.animate; ColorAnimation { duration: 110 } }
                                Behavior on border.color { enabled: webDavRoot.animate; ColorAnimation { duration: 110 } }

                                HoverHandler {
                                    id: taskGroupHover
                                    enabled: taskCard.isGroup
                                    cursorShape: Qt.PointingHandCursor
                                }
                                TapHandler {
                                    enabled: taskCard.isGroup
                                    onTapped: vm.openTransferGroup(model.taskId)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 12

                                    Rectangle {
                                        Layout.preferredWidth: 40
                                        Layout.preferredHeight: 40
                                        Layout.alignment: Qt.AlignTop
                                        radius: 10
                                        color: webDavRoot.withAlpha(taskCard.statusColor(), webDavRoot.darkTheme ? 0.18 : 0.11)
                                        border.color: webDavRoot.withAlpha(taskCard.statusColor(), 0.35)

                                        DavGlyph {
                                            anchors.centerIn: parent
                                            width: 18
                                            height: 18
                                            source: taskCard.taskDirection === "upload"
                                                ? "qrc:/app/icons/glyphs/webdav-upload.svg"
                                                : taskCard.taskDirection === "mkdir"
                                                    ? "qrc:/app/icons/glyphs/plus.svg"
                                                    : "qrc:/app/icons/glyphs/webdav-download.svg"
                                            iconColor: taskCard.statusColor()
                                        }

                                        Rectangle {
                                            visible: taskCard.isGroup && model.fileCount > 0
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            anchors.rightMargin: -4
                                            anchors.bottomMargin: -4
                                            width: Math.max(18, grpCountLbl.implicitWidth + 8)
                                            height: 18
                                            radius: 9
                                            color: webDavRoot.accentColor
                                            Label {
                                                id: grpCountLbl
                                                anchors.centerIn: parent
                                                text: String(model.fileCount)
                                                color: "#ffffff"
                                                font.pixelSize: 10
                                                font.bold: true
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        spacing: 5

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Label {
                                                Layout.fillWidth: true
                                                text: model.title
                                                color: webDavRoot.theme.text
                                                font.pixelSize: 14
                                                font.weight: Font.DemiBold
                                                elide: Text.ElideRight
                                            }
                                            Rectangle {
                                                Layout.preferredWidth: stLbl.implicitWidth + 14
                                                Layout.preferredHeight: 22
                                                radius: 7
                                                color: webDavRoot.withAlpha(taskCard.statusColor(), webDavRoot.darkTheme ? 0.18 : 0.10)
                                                Label {
                                                    id: stLbl
                                                    anchors.centerIn: parent
                                                    text: taskCard.statusText()
                                                    color: taskCard.statusColor()
                                                    font.pixelSize: 11
                                                    font.bold: true
                                                }
                                            }
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: taskCard.taskStatus === "failed" || taskCard.taskStatus === "retrying"
                                                ? taskCard.localizedDetail()
                                                : taskCard.taskDirection === "upload" ? taskCard.uploadStatusText()
                                                    : taskCard.taskDirection === "mkdir" ? taskCard.localizedDetail()
                                                    : model.target
                                            color: taskCard.taskStatus === "failed"
                                                ? webDavRoot.theme.danger
                                                : taskCard.taskStatus === "retrying" ? webDavRoot.theme.warning : webDavRoot.theme.muted
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            visible: taskCard.taskDirection !== "mkdir"

                                            Rectangle {
                                                id: cardProgTrack
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 6
                                                Layout.alignment: Qt.AlignVCenter
                                                radius: 3
                                                color: webDavRoot.theme.input
                                                border.color: webDavRoot.theme.border
                                                Rectangle {
                                                    anchors.left: parent.left
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    anchors.leftMargin: 1
                                                    width: Math.max(taskCard.taskStatus === "running" ? 5 : 0,
                                                        (cardProgTrack.width - 2) * Math.max(0, Math.min(1, model.progress)))
                                                    height: cardProgTrack.height - 2
                                                    radius: 2
                                                    color: taskCard.statusColor()
                                                    Behavior on width { enabled: webDavRoot.animate; NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                                                }
                                            }

                                            Label {
                                                Layout.preferredWidth: 36
                                                horizontalAlignment: Text.AlignRight
                                                text: Math.round(Math.max(0, Math.min(1, model.progress)) * 100) + "%"
                                                color: taskCard.statusColor()
                                                font.pixelSize: 11
                                                font.bold: true
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            Label {
                                                Layout.fillWidth: true
                                                text: taskCard.isGroup
                                                    ? model.completedFileCount + " / " + model.fileCount + " " + webDavRoot.t("transfers.files")
                                                    : model.bytesTotal > 0
                                                        ? webDavRoot.formatBytes(model.bytesDone) + " / " + webDavRoot.formatBytes(model.bytesTotal)
                                                        : taskCard.localizedDetail()
                                                color: webDavRoot.theme.muted
                                                font.pixelSize: 11
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                visible: taskCard.isGroup && model.bytesTotal >= 0
                                                text: webDavRoot.formatBytes(model.bytesDone) + " / " + webDavRoot.formatBytes(model.bytesTotal)
                                                color: webDavRoot.theme.muted
                                                font.pixelSize: 11
                                            }
                                            Label {
                                                visible: taskCard.taskStatus === "running" && model.bytesPerSecond > 0
                                                text: (taskCard.taskDirection === "upload" ? "\u2191 " : "\u2193 ")
                                                    + webDavRoot.formatBytes(model.bytesPerSecond) + "/s"
                                                color: webDavRoot.theme.text
                                                font.pixelSize: 11
                                                font.weight: Font.Medium
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillHeight: true
                                        spacing: 4

                                        RowLayout {
                                            Layout.alignment: Qt.AlignTop | Qt.AlignRight
                                            spacing: 4

                                            DavActionButton {
                                                visible: model.retryable
                                                implicitWidth: 28; implicitHeight: 28
                                                text: "\u21bb"
                                                tooltipText: taskCard.isGroup
                                                    ? webDavRoot.t("transfers.retryTask")
                                                    : taskCard.taskDirection === "upload"
                                                        ? webDavRoot.t("transfers.retryUpload")
                                                        : webDavRoot.t("transfers.retryFile")
                                                onClicked: vm.retryTransfer(model.taskId)
                                            }

                                            DavActionButton {
                                                visible: model.canPause || model.canResume
                                                implicitWidth: 28; implicitHeight: 28
                                                text: model.canResume ? "\u25b6" : "\u2016"
                                                tooltipText: taskCard.taskDirection === "upload"
                                                    ? (model.canResume ? webDavRoot.t("transfers.resumeUpload") : webDavRoot.t("transfers.pauseUpload"))
                                                    : (model.canResume ? webDavRoot.t("transfers.resume") : webDavRoot.t("transfers.pause"))
                                                onClicked: model.canResume ? vm.resumeTransfer(model.taskId) : vm.pauseTransfer(model.taskId)
                                            }

                                            DavActionButton {
                                                visible: model.cancellable && taskCard.taskStatus !== "done" && taskCard.taskStatus !== "canceled"
                                                implicitWidth: 28; implicitHeight: 28
                                                text: "\u00d7"
                                                tooltipText: taskCard.isGroup
                                                    ? webDavRoot.t("transfers.cancelTask")
                                                    : taskCard.taskDirection === "upload"
                                                        ? webDavRoot.t("transfers.cancelUpload")
                                                        : webDavRoot.t("transfers.cancelFile")
                                                onClicked: vm.cancelTransfer(model.taskId)
                                            }
                                        }

                                        Item { Layout.fillHeight: true }

                                        Label {
                                            visible: taskCard.isGroup
                                            Layout.alignment: Qt.AlignHCenter | Qt.AlignBottom
                                            text: "\u203a"
                                            color: taskGroupHover.hovered ? webDavRoot.accentColor : webDavRoot.theme.muted
                                            font.pixelSize: 22
                                            font.bold: true
                                        }
                                    }
                                }
                            }
                        }

                        ListView {
                            id: webDavTransferList
                            width: parent.width
                            height: parent.height
                            x: inlineTransfersView.showingDetails ? -width : 0
                            opacity: inlineTransfersView.showingDetails ? 0 : 1
                            enabled: !inlineTransfersView.showingDetails
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            spacing: 8
                            reuseItems: false
                            cacheBuffer: 260
                            bottomMargin: vm.webDavAudioPlaybackActive ? 116 : 16
                            model: vm.transferTasks
                            delegate: davTransferDelegateComp
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            remove: Transition {
                                SequentialAnimation {
                                    PropertyAction { property: "collapsingToZero"; value: true }
                                    NumberAnimation { property: "opacity"; to: 0; duration: 130 }
                                    PauseAnimation { duration: 180 }
                                }
                            }
                            removeDisplaced: Transition {
                                NumberAnimation { property: "y"; duration: 240; easing.type: Easing.OutCubic }
                            }
                            Behavior on x { enabled: webDavRoot.animate; NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
                            Behavior on opacity { enabled: webDavRoot.animate; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                        }

                        ListView {
                            id: webDavTransferDetailList
                            width: parent.width
                            height: parent.height
                            x: inlineTransfersView.showingDetails ? 0 : width
                            opacity: inlineTransfersView.showingDetails ? 1 : 0
                            enabled: inlineTransfersView.showingDetails
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            spacing: 8
                            reuseItems: true
                            cacheBuffer: 260
                            bottomMargin: vm.webDavAudioPlaybackActive ? 116 : 16
                            model: vm.transferDetailTasks
                            delegate: davTransferDelegateComp
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            Behavior on x { enabled: webDavRoot.animate; NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
                            Behavior on opacity { enabled: webDavRoot.animate; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                        }

                        // Inline Transfers empty state
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 48, 360)
                            visible: inlineTransfersView.visibleModel.count === 0
                            spacing: 8

                            DavGlyph {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 38
                                Layout.preferredHeight: 38
                                source: "qrc:/app/icons/glyphs/webdav-transfer.svg"
                                iconColor: webDavRoot.theme.subtle
                            }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: inlineTransfersView.showingDetails
                                    ? (vm.transferDetailFilter === "all"
                                        ? webDavRoot.t("transfers.emptyDetails")
                                        : webDavRoot.t("transfers.emptyFiltered"))
                                    : webDavRoot.t("transfers.empty")
                                color: webDavRoot.theme.text
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                            }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                text: inlineTransfersView.showingDetails
                                    ? (vm.transferDetailFilter === "all"
                                        ? webDavRoot.t("transfers.detailsSubtitle")
                                        : webDavRoot.t("transfers.emptyFilteredHint"))
                                    : webDavRoot.t("transfers.emptyHint")
                                color: webDavRoot.theme.muted
                                font.pixelSize: 13
                            }
                        }
                    }
                }

                // 7) Contextual Empty States
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 360)
                    spacing: 10
                    visible: {
                        if (dav.section === "transfers") return false
                        if (dav.section === "favorites") return dav.favorites.length === 0
                        if (dav.section === "recent") return dav.recentVisits.length === 0
                        if (dav.directoryLoading || dav.directoryError.length > 0) return false
                        if (dav.section === "video" && dav.viewLayout === "grid") {
                            return dav.files.count === 0 && dav.continueWatching.length === 0
                        }
                        if (dav.section === "audio") {
                            return dav.files.count === 0
                        }
                        return dav.items.count === 0
                    }

                    DavGlyph {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 38
                        Layout.preferredHeight: 38
                        source: dav.searchQuery.length > 0
                            ? "qrc:/app/icons/glyphs/webdav-search.svg"
                            : dav.section === "favorites" ? "qrc:/app/icons/glyphs/webdav-star.svg"
                            : dav.section === "recent" ? "qrc:/app/icons/glyphs/webdav-recent.svg"
                            : dav.section === "audio" ? "qrc:/app/icons/glyphs/webdav-audio.svg"
                            : dav.section === "video" ? "qrc:/app/icons/glyphs/webdav-video.svg"
                            : "qrc:/app/icons/glyphs/webdav-folder.svg"
                        iconColor: webDavRoot.theme.subtle
                    }

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        color: webDavRoot.theme.muted
                        font.pixelSize: 14
                        text: dav.searchQuery.length > 0
                            ? webDavRoot.t("webdav.searchEmpty").arg(dav.searchQuery)
                            : dav.section === "favorites" ? webDavRoot.t("webdav.favoritesEmpty")
                            : dav.section === "recent" ? webDavRoot.t("webdav.recentEmpty")
                            : dav.section === "audio" ? webDavRoot.t("webdav.audioEmpty")
                            : dav.section === "video" ? webDavRoot.t("webdav.videoEmpty")
                            : webDavRoot.t("webdav.empty")
                    }

                    DavActionButton {
                        visible: dav.searchQuery.length > 0
                        Layout.alignment: Qt.AlignHCenter
                        text: webDavRoot.t("webdav.clearSearch")
                        onClicked: dav.clearSearch()
                    }
                }
                } // end contentViewsLayer

                // Floating non-blocking loading pill during subfolder / breadcrumb / back navigation
                Rectangle {
                    id: folderLoadingPill
                    objectName: "webDavFolderLoadingPill"
                    anchors.centerIn: parent
                    z: 25
                    visible: webDavRoot.showFolderLoadingPill && dav.directoryLoading && dav.hasLoadedOnce
                        && !webDavRoot.isNonBrowseSection
                    opacity: visible ? 1.0 : 0.0
                    width: Math.min(parent.width - 48, loadingPillRow.implicitWidth + 32)
                    height: 52
                    radius: 14
                    color: webDavRoot.withAlpha(webDavRoot.theme.surface, webDavRoot.darkTheme ? 0.92 : 0.95)
                    border.color: webDavRoot.withAlpha(webDavRoot.accentColor, 0.40)

                    Behavior on opacity { enabled: webDavRoot.animate; NumberAnimation { duration: 130 } }

                    RowLayout {
                        id: loadingPillRow
                        anchors.centerIn: parent
                        spacing: 12

                        BusyIndicator {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            running: folderLoadingPill.visible
                        }

                        ColumnLayout {
                            spacing: 1
                            Label {
                                text: webDavRoot.t("webdav.loadingFolder")
                                color: webDavRoot.theme.text
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Label {
                                text: webDavRoot.t("webdav.loadingHint")
                                color: webDavRoot.theme.muted
                                font.pixelSize: 11
                            }
                        }
                    }
                }

                // Immediate floating preparing pill when opening a stream (e.g. encrypted HLS / remote prep)
                Rectangle {
                    id: playbackPreparingPill
                    objectName: "webDavPlaybackPreparingPill"
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: vm.webDavAudioPlaybackActive ? 114 : 22
                    z: 28
                    visible: dav.playbackPreparing
                    opacity: visible ? 1.0 : 0.0
                    width: Math.min(parent.width - 36, Math.max(260, prepPillRow.implicitWidth + 28))
                    height: 54
                    radius: 14
                    color: webDavRoot.withAlpha(webDavRoot.theme.surface, webDavRoot.darkTheme ? 0.94 : 0.97)
                    border.color: webDavRoot.withAlpha(webDavRoot.accentColor, 0.52)

                    Behavior on opacity { enabled: webDavRoot.animate; NumberAnimation { duration: 120 } }

                    RowLayout {
                        id: prepPillRow
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 10
                        spacing: 12

                        BusyIndicator {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            running: playbackPreparingPill.visible
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label {
                                Layout.fillWidth: true
                                text: webDavRoot.t("webdav.preparingPlayback")
                                color: webDavRoot.theme.text
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: dav.preparingPlaybackTitle.length > 0
                                    ? dav.preparingPlaybackTitle
                                    : webDavRoot.t("webdav.preparingHint")
                                color: webDavRoot.theme.muted
                                font.pixelSize: 11
                                elide: Text.ElideMiddle
                            }
                        }

                        DavActionButton {
                            implicitHeight: 28
                            text: webDavRoot.t("action.cancel")
                            onClicked: dav.cancelPlaybackPreparation()
                        }
                    }
                }
            }
        }

        // ==================== RIGHT DETAILS DRAWER (Stage 4) ====================
        Rectangle {
            id: detailsDrawer
            objectName: "webDavDetailsDrawer"
            Layout.fillHeight: true
            Layout.preferredWidth: dav.detailsOpen && !webDavRoot.isTransfersSection ? 316 : 0
            Layout.maximumWidth: 316
            visible: Layout.preferredWidth > 1
            clip: true
            radius: 12
            color: webDavRoot.theme.elevated
            border.color: webDavRoot.theme.border

            Behavior on Layout.preferredWidth {
                enabled: webDavRoot.animate
                NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
            }

            readonly property var info: dav.selectedItem || ({})

            Flickable {
                anchors.fill: parent
                anchors.margins: 14
                contentHeight: detailsCol.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                ColumnLayout {
                    id: detailsCol
                    width: parent.width
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: webDavRoot.t("webdav.details")
                            color: webDavRoot.theme.text
                            font.pixelSize: 15
                            font.bold: true
                        }
                        DavActionButton {
                            implicitWidth: 28; implicitHeight: 28; glyphSize: 14
                            iconSource: "qrc:/app/icons/glyphs/x.svg"
                            onClicked: dav.closeDetails()
                        }
                    }

                    // Preview box (zero-overflow rounded cover)
                    DavRoundedCover {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 156
                        topRadius: 11
                        bottomRadius: 11
                        accent: webDavRoot.categoryColor(detailsDrawer.info.category || "file")
                        imageUrl: detailsDrawer.info.coverLocalUrl || ""
                        glyphSource: webDavRoot.categoryIcon(detailsDrawer.info.category || "file")
                        glyphSize: 34
                        emblemMode: true
                    }

                    Label {
                        Layout.fillWidth: true
                        text: detailsDrawer.info.displayTitle || detailsDrawer.info.name || ""
                        color: webDavRoot.theme.text
                        font.pixelSize: 15
                        font.bold: true
                        wrapMode: Text.WrapAnywhere
                    }

                    // Primary actions
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        DavActionButton {
                            Layout.fillWidth: true
                            primary: true
                            readonly property bool preparingThis: dav.playbackPreparing
                                && detailsDrawer.info.canonicalUrl === dav.preparingPlaybackUrl
                            visible: !!detailsDrawer.info.directory || !!detailsDrawer.info.playable || !!detailsDrawer.info.audioPlayable
                            enabled: !preparingThis
                            text: preparingThis
                                ? webDavRoot.t("webdav.preparingPlayback")
                                : detailsDrawer.info.directory
                                    ? webDavRoot.t("webdav.open")
                                    : (detailsDrawer.info.resumePosition > 0 && !detailsDrawer.info.completed
                                        ? webDavRoot.t("webdav.resume") : webDavRoot.t("webdav.play"))
                            onClicked: dav.openItemByUrl(detailsDrawer.info.canonicalUrl)
                        }
                        DavActionButton {
                            iconSource: "qrc:/app/icons/glyphs/webdav-download.svg"
                            text: webDavRoot.t("action.download")
                            onClicked: dav.downloadItemByUrl(detailsDrawer.info.canonicalUrl)
                        }
                        DavActionButton {
                            implicitWidth: 34
                            iconSource: "qrc:/app/icons/glyphs/webdav-star.svg"
                            iconTint: detailsDrawer.info.favorite ? "#F59E0B" : webDavRoot.theme.muted
                            tooltipText: detailsDrawer.info.favorite
                                ? webDavRoot.t("webdav.unfavorite") : webDavRoot.t("webdav.favorite")
                            onClicked: dav.toggleFavoriteByUrl(detailsDrawer.info.canonicalUrl)
                        }
                    }

                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: webDavRoot.theme.border }

                    // Metadata key-value rows
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        component DetailRow: ColumnLayout {
                            property string label: ""
                            property string value: ""
                            property bool monospace: false
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                text: label
                                color: webDavRoot.theme.muted
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: value.length > 0 ? value : "—"
                                color: webDavRoot.theme.text
                                font.pixelSize: 13
                                font.family: monospace ? "monospace" : font.family
                                wrapMode: Text.WrapAnywhere
                            }
                        }

                        DetailRow {
                            label: webDavRoot.t("webdav.path")
                            value: detailsDrawer.info.relativePath || ""
                        }
                        DetailRow {
                            label: webDavRoot.t("webdav.colType")
                            value: webDavRoot.categoryLabel(detailsDrawer.info.category || "file", detailsDrawer.info.name || "")
                                + (detailsDrawer.info.contentType ? " (" + detailsDrawer.info.contentType + ")" : "")
                        }
                        DetailRow {
                            label: webDavRoot.t("webdav.colSize")
                            value: detailsDrawer.info.directory || (detailsDrawer.info.bytes === undefined) || detailsDrawer.info.bytes < 0
                                ? "—" : webDavRoot.formatBytes(detailsDrawer.info.bytes)
                        }
                        DetailRow {
                            label: webDavRoot.t("webdav.colModified")
                            value: webDavRoot.formatModified(detailsDrawer.info.lastModifiedEpoch)
                        }
                        DetailRow {
                            visible: !!detailsDrawer.info.playable && (detailsDrawer.info.resumePosition > 0 || detailsDrawer.info.completed)
                            label: webDavRoot.t("webdav.progress")
                            value: detailsDrawer.info.completed
                                ? webDavRoot.t("webdav.completed")
                                : webDavRoot.formatTime(detailsDrawer.info.resumePosition || 0)
                                    + (detailsDrawer.info.knownDuration > 0
                                        ? " / " + webDavRoot.formatTime(detailsDrawer.info.knownDuration) : "")
                        }
                        DetailRow {
                            visible: !!detailsDrawer.info.playable && detailsDrawer.info.mediaProbeState === "pending"
                            label: webDavRoot.t("webdav.mediaInfo")
                            value: webDavRoot.t("webdav.mediaInfoLoading")
                        }
                        DetailRow {
                            visible: !!detailsDrawer.info.playable && (detailsDrawer.info.videoWidth > 0 || detailsDrawer.info.videoCodec || detailsDrawer.info.audioCodec)
                            label: webDavRoot.t("webdav.mediaInfo")
                            value: webDavRoot.mediaSummary(detailsDrawer.info.videoWidth, detailsDrawer.info.videoHeight,
                                detailsDrawer.info.videoCodec, detailsDrawer.info.audioCodec, detailsDrawer.info.hdr)
                                + (detailsDrawer.info.mediaDuration > 0 ? " · " + webDavRoot.formatTime(detailsDrawer.info.mediaDuration) : "")
                        }
                        DetailRow {
                            visible: !!detailsDrawer.info.playable && detailsDrawer.info.mediaBitrate > 0
                            label: webDavRoot.t("webdav.bitrate")
                            value: webDavRoot.formatBitrate(detailsDrawer.info.mediaBitrate)
                        }
                        DetailRow {
                            visible: !!detailsDrawer.info.playable && (detailsDrawer.info.audioTrackCount > 0 || detailsDrawer.info.subtitleTrackCount > 0)
                            label: webDavRoot.t("webdav.tracks")
                            value: detailsDrawer.info.audioTrackCount + " " + webDavRoot.t("webdav.audioTracks")
                                + " · " + detailsDrawer.info.subtitleTrackCount + " " + webDavRoot.t("webdav.subtitleTracks")
                        }

                        // Encrypted M3U8S/M3U8SP section (strictly respects visibility switches!)
                        DetailRow {
                            visible: !!detailsDrawer.info.encryptedHls && vm.webDavShowM3u8sSourceFileName
                                && (detailsDrawer.info.sourceFileName || "").length > 0
                            label: webDavRoot.t("webdav.originalFileName")
                            value: detailsDrawer.info.sourceFileName || ""
                        }
                        DetailRow {
                            visible: !!detailsDrawer.info.encryptedHls
                            label: webDavRoot.t("webdav.storageFileName")
                            value: detailsDrawer.info.name || ""
                            monospace: true
                        }
                        RowLayout {
                            visible: !!detailsDrawer.info.encryptedHls && vm.webDavShowM3u8sIdentifier
                                && (detailsDrawer.info.identifierPreview || "").length > 0
                            Layout.fillWidth: true
                            spacing: 6
                            DetailRow {
                                label: webDavRoot.t("m3u8s.identifier")
                                value: detailsDrawer.info.identifierPreview || ""
                                monospace: true
                            }
                            DavActionButton {
                                implicitWidth: 30; implicitHeight: 30; glyphSize: 14
                                iconSource: "qrc:/app/icons/glyphs/copy.svg"
                                tooltipText: webDavRoot.t("webdav.copyIdentifier")
                                onClicked: webDavRoot.triggerCopyToast(detailsDrawer.info.identifierPreview || "")
                            }
                        }

                        DavActionButton {
                            visible: !!detailsDrawer.info.encryptedHls
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            text: webDavRoot.t("webdav.tsslExport")
                            onClicked: dav.exportTsslByUrl(detailsDrawer.info.canonicalUrl)
                        }
                    }
                }
            }
        }
    }

    // Shared right-click / more context menu
    DavMenu {
        id: itemContextMenu
        DavMenuItem {
            visible: !!webDavRoot.contextItem.directory || !!webDavRoot.contextItem.playable || !!webDavRoot.contextItem.audioPlayable
            glyphSource: webDavRoot.contextItem.directory
                ? "qrc:/app/icons/glyphs/webdav-folder.svg"
                : webDavRoot.contextItem.audioPlayable
                    ? "qrc:/app/icons/glyphs/webdav-audio.svg"
                    : "qrc:/app/icons/glyphs/webdav-video.svg"
            glyphTint: webDavRoot.accentColor
            text: webDavRoot.contextItem.directory ? webDavRoot.t("webdav.open") : webDavRoot.t("webdav.play")
            onTriggered: {
                webDavRoot.captureCurrentViewport()
                dav.openItemByUrl(webDavRoot.contextItem.canonicalUrl)
            }
        }
        DavMenuItem {
            glyphSource: "qrc:/app/icons/glyphs/webdav-info.svg"
            text: webDavRoot.t("webdav.details")
            onTriggered: dav.openDetailsByUrl(webDavRoot.contextItem.canonicalUrl)
        }
        DavMenuItem {
            glyphSource: "qrc:/app/icons/glyphs/webdav-star.svg"
            glyphTint: webDavRoot.contextItem.favorite ? "#F59E0B" : webDavRoot.theme.muted
            text: webDavRoot.contextItem.favorite ? webDavRoot.t("webdav.unfavorite") : webDavRoot.t("webdav.favorite")
            onTriggered: dav.toggleFavoriteByUrl(webDavRoot.contextItem.canonicalUrl)
        }
        DavMenuItem {
            glyphSource: "qrc:/app/icons/glyphs/webdav-download.svg"
            text: webDavRoot.t("action.download")
            onTriggered: dav.downloadItemByUrl(webDavRoot.contextItem.canonicalUrl)
        }
        DavMenuSeparator {
            visible: !!webDavRoot.contextItem.encryptedHls
        }
        DavMenuItem {
            visible: !!webDavRoot.contextItem.encryptedHls && vm.webDavShowM3u8sIdentifier
                && (webDavRoot.contextItem.identifierPreview || "").length > 0
            glyphSource: "qrc:/app/icons/glyphs/copy.svg"
            text: webDavRoot.t("webdav.copyIdentifier")
            onTriggered: webDavRoot.triggerCopyToast(webDavRoot.contextItem.identifierPreview || "")
        }
        DavMenuItem {
            visible: !!webDavRoot.contextItem.encryptedHls
            glyphSource: "qrc:/app/icons/glyphs/webdav-encrypted.svg"
            glyphTint: webDavRoot.categoryColor("encrypted")
            text: webDavRoot.t("webdav.tsslExport")
            onTriggered: dav.exportTsslByUrl(webDavRoot.contextItem.canonicalUrl)
        }
    }
}
