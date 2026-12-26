import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

Item {
    id: panel

    required property var theme
    required property bool darkTheme
    required property var vm
    required property color accentColor
    required property var tFunc
    required property var formatBytesFunc
    required property var withAlphaFunc

    property bool showHeader: false
    property bool showBackToServices: false
    property bool allowQuickUpload: false
    property real listBottomMargin: 16

    readonly property bool animate: visible && vm.pageTransitionsEnabled
    readonly property bool showingDetails: vm.selectedTransferGroupId.length > 0
    readonly property var visibleModel: showingDetails ? vm.transferDetailTasks : vm.transferTasks
    readonly property ListView activeListView: showingDetails ? detailListView : mainListView
    readonly property bool hasAnyActiveSpeed: vm.transferDownloadBytesPerSecond > 0 || vm.transferUploadBytesPerSecond > 0
    readonly property bool hasBothDirectionsActive: vm.transferDownloadBytesPerSecond > 0 && vm.transferUploadBytesPerSecond > 0

    function t(key) { return tFunc(key) }
    function formatBytes(bytes) { return formatBytesFunc(bytes) }
    function withAlpha(c, a) { return withAlphaFunc(c, a) }

    function filterLabel(filter) {
        switch (filter) {
        case "incomplete": return panel.t("transfers.filterIncomplete")
        case "completed": return panel.t("transfers.filterCompleted")
        case "failed": return panel.t("transfers.filterFailed")
        case "canceled": return panel.t("transfers.filterCanceled")
        default: return panel.t("transfers.filterAll")
        }
    }

    // Monochrome tinted SVG glyph (compatible with GPU and software renderers)
    component TransferSvgGlyph: Item {
        id: svgGlyph
        property url source
        property color iconColor: panel.theme.text

        Image {
            id: rawImg
            anchors.fill: parent
            source: svgGlyph.source
            sourceSize.width: Math.max(1, Math.round(width * 2))
            sourceSize.height: Math.max(1, Math.round(height * 2))
            fillMode: Image.PreserveAspectFit
            visible: false
        }
        MultiEffect {
            anchors.fill: parent
            source: rawImg
            autoPaddingEnabled: false
            colorization: 1
            colorizationColor: svgGlyph.iconColor
        }
    }

    // Crisp anti-aliased SF-Symbols-style vector micro-icons (zero font baseline drift)
    component TransferCanvasIcon: Canvas {
        id: cIcon
        property string kind: "pause"
        property color iconColor: panel.theme.text
        antialiasing: true

        onKindChanged: requestPaint()
        onIconColorChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            var w = width
            var h = height
            if (w <= 0 || h <= 0) return
            ctx.clearRect(0, 0, w, h)
            ctx.save()
            ctx.strokeStyle = iconColor
            ctx.fillStyle = iconColor
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            ctx.lineWidth = Math.max(1.5, Math.min(w, h) * 0.115)

            if (kind === "chevronLeft") {
                ctx.beginPath()
                ctx.moveTo(w * 0.62, h * 0.20)
                ctx.lineTo(w * 0.32, h * 0.50)
                ctx.lineTo(w * 0.62, h * 0.80)
                ctx.stroke()
            } else if (kind === "chevronRight") {
                ctx.beginPath()
                ctx.moveTo(w * 0.38, h * 0.20)
                ctx.lineTo(w * 0.68, h * 0.50)
                ctx.lineTo(w * 0.38, h * 0.80)
                ctx.stroke()
            } else if (kind === "pause") {
                var bw = w * 0.17
                var bh = h * 0.54
                var br = bw * 0.42
                ctx.beginPath()
                ctx.roundedRect(w * 0.27, h * 0.23, bw, bh, br, br)
                ctx.roundedRect(w * 0.56, h * 0.23, bw, bh, br, br)
                ctx.fill()
            } else if (kind === "play") {
                ctx.beginPath()
                ctx.moveTo(w * 0.33, h * 0.22)
                ctx.lineTo(w * 0.76, h * 0.50)
                ctx.lineTo(w * 0.33, h * 0.78)
                ctx.closePath()
                ctx.fill()
            } else if (kind === "retry") {
                ctx.lineWidth = Math.max(1.5, Math.min(w, h) * 0.11)
                ctx.beginPath()
                ctx.arc(w * 0.50, h * 0.52, w * 0.31, -Math.PI * 0.30, Math.PI * 1.25, false)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(w * 0.56, h * 0.14)
                ctx.lineTo(w * 0.73, h * 0.28)
                ctx.lineTo(w * 0.53, h * 0.36)
                ctx.stroke()
            } else if (kind === "close") {
                ctx.beginPath()
                ctx.moveTo(w * 0.28, h * 0.28)
                ctx.lineTo(w * 0.72, h * 0.72)
                ctx.moveTo(w * 0.72, h * 0.28)
                ctx.lineTo(w * 0.28, h * 0.72)
                ctx.stroke()
            } else if (kind === "check") {
                ctx.lineWidth = Math.max(1.7, Math.min(w, h) * 0.12)
                ctx.beginPath()
                ctx.moveTo(w * 0.20, h * 0.53)
                ctx.lineTo(w * 0.42, h * 0.74)
                ctx.lineTo(w * 0.80, h * 0.28)
                ctx.stroke()
            }
            ctx.restore()
        }
    }

    // Apple pill button with subtle hover sheen & tactile press bounce
    component TransferCapsuleButton: Button {
        id: capBtn
        property string canvasIcon: ""
        property url svgIcon: ""
        property bool primary: false
        property bool dangerHover: false
        property string tooltipText: ""

        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        implicitHeight: 32
        leftPadding: text.length > 0 ? 13 : 9
        rightPadding: text.length > 0 ? 13 : 9
        topPadding: 0
        bottomPadding: 0
        scale: down ? 0.95 : 1.0
        opacity: enabled ? 1.0 : 0.45
        Accessible.name: tooltipText.length > 0 ? tooltipText : text
        ToolTip.visible: tooltipText.length > 0 && hovered
        ToolTip.text: tooltipText

        Behavior on scale {
            enabled: panel.animate
            NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
        }

        background: Rectangle {
            radius: capBtn.height / 2
            color: capBtn.primary
                ? (capBtn.hovered ? Qt.lighter(panel.accentColor, 1.08) : panel.accentColor)
                : (capBtn.dangerHover && capBtn.hovered
                    ? panel.withAlpha(panel.theme.danger, panel.darkTheme ? 0.18 : 0.11)
                    : (capBtn.hovered ? panel.theme.elevatedHover : panel.theme.elevated))
            border.width: 1
            border.color: capBtn.visualFocus
                ? panel.accentColor
                : capBtn.primary
                    ? "transparent"
                    : (capBtn.dangerHover && capBtn.hovered
                        ? panel.withAlpha(panel.theme.danger, 0.42)
                        : panel.theme.border)
            Behavior on color {
                enabled: panel.animate
                ColorAnimation { duration: 120 }
            }
            Behavior on border.color {
                enabled: panel.animate
                ColorAnimation { duration: 120 }
            }
        }

        contentItem: RowLayout {
            spacing: capBtn.text.length > 0 && (capBtn.canvasIcon.length > 0 || capBtn.svgIcon.toString().length > 0) ? 6 : 0

            TransferCanvasIcon {
                visible: capBtn.canvasIcon.length > 0
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                Layout.alignment: Qt.AlignVCenter
                kind: capBtn.canvasIcon
                iconColor: capBtn.primary ? "#ffffff"
                    : (capBtn.dangerHover && capBtn.hovered ? panel.theme.danger : panel.theme.text)
            }

            TransferSvgGlyph {
                visible: capBtn.canvasIcon.length === 0 && capBtn.svgIcon.toString().length > 0
                Layout.preferredWidth: 15
                Layout.preferredHeight: 15
                Layout.alignment: Qt.AlignVCenter
                source: capBtn.svgIcon
                iconColor: capBtn.primary ? "#ffffff"
                    : (capBtn.dangerHover && capBtn.hovered ? panel.theme.danger : panel.theme.text)
            }

            Label {
                visible: capBtn.text.length > 0
                text: capBtn.text
                color: capBtn.primary ? "#ffffff"
                    : (capBtn.dangerHover && capBtn.hovered ? panel.theme.danger : panel.theme.text)
                font.pixelSize: 12
                font.weight: Font.DemiBold
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }

    // Animated counter cell inside the Queue Bento Card
    component BentoCounterCell: ColumnLayout {
        id: counterCell
        property string label: ""
        property int countValue: 0
        property color dotColor: panel.theme.muted
        property color activeTextColor: panel.theme.text
        property bool pulseDot: false

        Layout.fillWidth: true
        Layout.fillHeight: false
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignVCenter
        spacing: 4

        onCountValueChanged: {
            if (panel.animate) {
                countPopAnim.restart()
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillHeight: false
            spacing: 5

            Rectangle {
                id: statusDot
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                radius: 3
                color: counterCell.countValue > 0 ? counterCell.dotColor : panel.withAlpha(panel.theme.muted, 0.45)

                SequentialAnimation on opacity {
                    running: panel.animate && counterCell.pulseDot && counterCell.countValue > 0
                    loops: Animation.Infinite
                    NumberAnimation { from: 1.0; to: 0.35; duration: 850; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 0.35; to: 1.0; duration: 850; easing.type: Easing.InOutSine }
                }
                onVisibleChanged: if (!counterCell.pulseDot || counterCell.countValue === 0) opacity = 1.0
            }

            Label {
                text: counterCell.label
                color: panel.theme.muted
                font.pixelSize: 11
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
        }

        Label {
            id: countNumberLabel
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: String(counterCell.countValue)
            color: counterCell.countValue > 0 ? counterCell.activeTextColor : panel.theme.text
            font.pixelSize: 20
            font.weight: Font.DemiBold
            elide: Text.ElideRight

            SequentialAnimation {
                id: countPopAnim
                NumberAnimation { target: countNumberLabel; property: "scale"; from: 1.0; to: 1.15; duration: 85; easing.type: Easing.OutQuad }
                NumberAnimation { target: countNumberLabel; property: "scale"; from: 1.15; to: 1.0; duration: 150; easing.type: Easing.OutBack }
            }
        }
    }

    // Apple Bento surface card with subtle top inner sheen
    component BentoMetricCard: Rectangle {
        id: bentoCard
        property color glowTint: "transparent"
        radius: 14
        color: panel.theme.elevated
        border.width: 1
        border.color: glowTint.a > 0.01
            ? panel.withAlpha(glowTint, panel.darkTheme ? 0.34 : 0.24)
            : panel.theme.border
        clip: true

        Behavior on border.color {
            enabled: panel.animate
            ColorAnimation { duration: 180 }
        }

        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.margins: 1
            radius: Math.max(0, bentoCard.radius - 1)
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: bentoCard.glowTint.a > 0.01
                        ? panel.withAlpha(bentoCard.glowTint, panel.darkTheme ? 0.10 : 0.06)
                        : panel.withAlpha("#ffffff", panel.darkTheme ? 0.035 : 0.45)
                }
                GradientStop { position: 0.55; color: "transparent" }
            }
        }
    }

    onShowingDetailsChanged: {
        if (panel.animate) {
            headerSlideAnim.from = showingDetails ? 10 : -10
            headerTransitionAnim.restart()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        // Optional standalone header (used by Main.qml TransfersPage; WebDavPage renders its aligned top header)
        RowLayout {
            visible: panel.showHeader
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: 10

            TransferCapsuleButton {
                visible: panel.showingDetails
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: 34
                implicitHeight: 34
                canvasIcon: "chevronLeft"
                tooltipText: panel.t("transfers.title")
                onClicked: panel.vm.closeTransferGroup()
            }

            ColumnLayout {
                id: standaloneHeaderTitles
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.alignment: Qt.AlignVCenter
                spacing: 2
                transform: Translate { id: headerSlideX }

                ParallelAnimation {
                    id: headerTransitionAnim
                    NumberAnimation {
                        id: headerSlideAnim
                        target: headerSlideX
                        property: "x"
                        from: 10
                        to: 0
                        duration: 200
                        easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        target: standaloneHeaderTitles
                        property: "opacity"
                        from: 0.3
                        to: 1.0
                        duration: 180
                        easing.type: Easing.OutCubic
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    spacing: 8

                    Label {
                        text: panel.showingDetails
                            ? panel.vm.selectedTransferGroupTitle
                            : panel.t("transfers.title")
                        color: panel.theme.text
                        font.pixelSize: 22
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                        Layout.maximumWidth: Math.max(160, standaloneHeaderTitles.width - 90)
                    }

                    Rectangle {
                        visible: !panel.showingDetails && panel.vm.activeTransferCount > 0
                        Layout.preferredHeight: 22
                        Layout.preferredWidth: activePillRow.implicitWidth + 14
                        radius: 11
                        color: panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.18 : 0.11)
                        border.width: 1
                        border.color: panel.withAlpha(panel.accentColor, 0.30)

                        RowLayout {
                            id: activePillRow
                            anchors.centerIn: parent
                            spacing: 5

                            Rectangle {
                                Layout.preferredWidth: 6
                                Layout.preferredHeight: 6
                                radius: 3
                                color: panel.accentColor
                            }

                            Label {
                                text: String(panel.vm.activeTransferCount)
                                color: panel.accentColor
                                font.pixelSize: 11
                                font.weight: Font.Bold
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: panel.showingDetails
                        ? panel.t("transfers.detailsSubtitle")
                        : panel.t("transfers.subtitle")
                    color: panel.theme.muted
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }

            TransferCapsuleButton {
                visible: !panel.showingDetails
                    && (panel.vm.completedTransferCount + panel.vm.failedTransferCount > 0)
                Layout.alignment: Qt.AlignVCenter
                canvasIcon: "check"
                text: panel.t("transfers.clearFinished")
                onClicked: panel.vm.clearFinishedTransfers()
            }

            TransferCapsuleButton {
                visible: panel.showBackToServices
                Layout.alignment: Qt.AlignVCenter
                canvasIcon: "chevronLeft"
                text: panel.t("action.backToServices")
                onClicked: panel.vm.backToHome()
            }
        }

        // ==================== APPLE BENTO TELEMETRY STRIP ====================
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 76
            Layout.minimumHeight: 76
            Layout.maximumHeight: 76
            spacing: 10

            // Card 1: Queue Counts Trio (Pending / Completed / Failed)
            BentoMetricCard {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                Layout.horizontalStretchFactor: 14
                glowTint: panel.vm.activeTransferCount > 0 ? panel.accentColor : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 0

                    BentoCounterCell {
                        label: panel.t("transfers.pending")
                        countValue: panel.vm.activeTransferCount
                        dotColor: panel.accentColor
                        activeTextColor: panel.accentColor
                        pulseDot: true
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 34
                        Layout.alignment: Qt.AlignVCenter
                        color: panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.08 : 0.07)
                    }

                    BentoCounterCell {
                        label: panel.t("transfers.completed")
                        countValue: panel.vm.completedTransferCount
                        dotColor: panel.theme.success
                        activeTextColor: panel.theme.success
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 34
                        Layout.alignment: Qt.AlignVCenter
                        color: panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.08 : 0.07)
                    }

                    BentoCounterCell {
                        label: panel.t("transfers.failed")
                        countValue: panel.vm.failedTransferCount
                        dotColor: panel.theme.danger
                        activeTextColor: panel.theme.danger
                    }
                }
            }

            // Card 2: Live Throughput & Average Speed Card
            BentoMetricCard {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                Layout.horizontalStretchFactor: 11
                glowTint: panel.hasAnyActiveSpeed ? panel.accentColor : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 11

                    Rectangle {
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        Layout.alignment: Qt.AlignVCenter
                        radius: 10
                        color: panel.withAlpha(panel.accentColor,
                            panel.hasAnyActiveSpeed ? (panel.darkTheme ? 0.20 : 0.13) : (panel.darkTheme ? 0.09 : 0.06))
                        border.width: 1
                        border.color: panel.withAlpha(panel.accentColor, panel.hasAnyActiveSpeed ? 0.34 : 0.14)

                        Behavior on color { enabled: panel.animate; ColorAnimation { duration: 180 } }

                        Item {
                            anchors.fill: parent

                            TransferSvgGlyph {
                                id: speedHeroGlyph
                                anchors.centerIn: parent
                                width: 17
                                height: 17
                                source: panel.vm.transferUploadBytesPerSecond > 0 && panel.vm.transferDownloadBytesPerSecond === 0
                                    ? "qrc:/app/icons/glyphs/webdav-upload.svg"
                                    : (panel.hasBothDirectionsActive
                                        ? "qrc:/app/icons/glyphs/webdav-transfer.svg"
                                        : "qrc:/app/icons/glyphs/webdav-download.svg")
                                iconColor: panel.hasAnyActiveSpeed ? panel.accentColor : panel.theme.muted

                                SequentialAnimation on anchors.verticalCenterOffset {
                                    running: panel.animate && panel.hasAnyActiveSpeed
                                    loops: Animation.Infinite
                                    NumberAnimation { from: -1.5; to: 1.5; duration: 750; easing.type: Easing.InOutSine }
                                    NumberAnimation { from: 1.5; to: -1.5; duration: 750; easing.type: Easing.InOutSine }
                                }
                                onVisibleChanged: if (!panel.hasAnyActiveSpeed) anchors.verticalCenterOffset = 0
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: panel.t("transfers.speed")
                            color: panel.theme.muted
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Label {
                            Layout.fillWidth: true
                            readonly property bool upPrimary: panel.vm.transferUploadBytesPerSecond > 0
                                && panel.vm.transferDownloadBytesPerSecond === 0
                            text: upPrimary
                                ? "\u2191 " + panel.formatBytes(panel.vm.transferUploadBytesPerSecond) + "/s"
                                : "\u2193 " + panel.formatBytes(panel.vm.transferDownloadBytesPerSecond) + "/s"
                            color: panel.hasAnyActiveSpeed ? panel.accentColor : panel.theme.text
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Label {
                            Layout.fillWidth: true
                            readonly property real avgBytes: (panel.vm.transferUploadBytesPerSecond > 0
                                && panel.vm.transferDownloadBytesPerSecond === 0)
                                ? panel.vm.transferAverageUploadBytesPerSecond
                                : panel.vm.transferAverageDownloadBytesPerSecond
                            text: panel.hasBothDirectionsActive
                                ? "\u2191 " + panel.formatBytes(panel.vm.transferUploadBytesPerSecond) + "/s"
                                : (panel.t("transfers.averageSpeed") + " · " + panel.formatBytes(avgBytes) + "/s")
                            color: panel.hasBothDirectionsActive ? panel.theme.success : panel.theme.muted
                            font.pixelSize: 11
                            font.weight: panel.hasBothDirectionsActive ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            // Card 3: Remaining Bytes Carousel Card (auto-rotates or click-to-flip when both up & down active)
            BentoMetricCard {
                id: remainingBento
                visible: panel.width >= 620
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                Layout.horizontalStretchFactor: 9

                readonly property bool hasDown: panel.vm.transferHasActiveDownloads
                readonly property bool hasUp: panel.vm.transferHasActiveUploads
                readonly property bool hasRemaining: panel.vm.transferRemainingBytes > 0
                    || panel.vm.transferRemainingUploadBytes > 0
                readonly property bool rotating: hasDown && hasUp
                property bool flipUpload: false
                readonly property bool showUpload: rotating ? flipUpload : (hasUp && !hasDown)
                glowTint: hasRemaining ? panel.theme.warning : "transparent"

                onRotatingChanged: flipUpload = false

                Timer {
                    id: remainingCarouselTimer
                    interval: 4000
                    repeat: true
                    running: panel.visible && remainingBento.rotating
                    onTriggered: remainingBento.flipUpload = !remainingBento.flipUpload
                }

                // Subtle carousel page dots when both directions are active
                Row {
                    visible: remainingBento.rotating
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.topMargin: 9
                    anchors.rightMargin: 11
                    spacing: 4

                    Rectangle {
                        width: !remainingBento.showUpload ? 10 : 5
                        height: 5
                        radius: 2.5
                        color: !remainingBento.showUpload ? panel.accentColor : panel.withAlpha(panel.theme.muted, 0.35)
                        Behavior on width { enabled: panel.animate; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                    }
                    Rectangle {
                        width: remainingBento.showUpload ? 10 : 5
                        height: 5
                        radius: 2.5
                        color: remainingBento.showUpload ? panel.accentColor : panel.withAlpha(panel.theme.muted, 0.35)
                        Behavior on width { enabled: panel.animate; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 11

                    Rectangle {
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        Layout.alignment: Qt.AlignVCenter
                        radius: 10
                        color: remainingBento.hasRemaining
                            ? panel.withAlpha(panel.theme.warning, panel.darkTheme ? 0.18 : 0.12)
                            : panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.06 : 0.045)
                        border.width: 1
                        border.color: remainingBento.hasRemaining
                            ? panel.withAlpha(panel.theme.warning, 0.32)
                            : panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.10 : 0.08)

                        Behavior on color { enabled: panel.animate; ColorAnimation { duration: 180 } }

                        TransferSvgGlyph {
                            anchors.centerIn: parent
                            width: 17
                            height: 17
                            source: "qrc:/app/icons/glyphs/clock.svg"
                            iconColor: remainingBento.hasRemaining ? panel.theme.warning : panel.theme.muted
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        ColumnLayout {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            x: !remainingBento.showUpload ? 0 : -18
                            opacity: !remainingBento.showUpload ? 1.0 : 0.0
                            visible: opacity > 0.005
                            spacing: 2

                            Behavior on x { enabled: panel.animate; NumberAnimation { duration: 230; easing.type: Easing.OutCubic } }
                            Behavior on opacity { enabled: panel.animate; NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

                            Label {
                                Layout.fillWidth: true
                                text: panel.t("transfers.remainingDownload")
                                color: panel.theme.muted
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.fillWidth: true
                                text: panel.vm.transferRemainingBytes >= 0
                                    ? panel.formatBytes(panel.vm.transferRemainingBytes)
                                    : panel.t("transfers.unknown")
                                color: panel.vm.transferRemainingBytes > 0 ? panel.theme.warning : panel.theme.text
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                        }

                        ColumnLayout {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            x: remainingBento.showUpload ? 0 : 18
                            opacity: remainingBento.showUpload ? 1.0 : 0.0
                            visible: opacity > 0.005
                            spacing: 2

                            Behavior on x { enabled: panel.animate; NumberAnimation { duration: 230; easing.type: Easing.OutCubic } }
                            Behavior on opacity { enabled: panel.animate; NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

                            Label {
                                Layout.fillWidth: true
                                text: panel.t("transfers.remainingUpload")
                                color: panel.theme.muted
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.fillWidth: true
                                text: panel.vm.transferRemainingUploadBytes >= 0
                                    ? panel.formatBytes(panel.vm.transferRemainingUploadBytes)
                                    : panel.t("transfers.unknown")
                                color: panel.vm.transferRemainingUploadBytes > 0 ? panel.theme.warning : panel.theme.text
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: remainingBento.rotating
                    hoverEnabled: true
                    cursorShape: remainingBento.rotating ? Qt.PointingHandCursor : Qt.ArrowCursor
                    ToolTip.visible: containsMouse && remainingBento.rotating
                    ToolTip.text: panel.t("transfers.remainingSwitchHint")
                    onClicked: {
                        remainingBento.flipUpload = !remainingBento.showUpload
                        remainingCarouselTimer.restart()
                    }
                }
            }
        }

        // ==================== MACOS SLIDING SEGMENTED FILTER BAR (GROUP DETAILS) ====================
        Item {
            id: filterBarReveal
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: panel.showingDetails ? 38 : 0
            Layout.minimumHeight: 0
            Layout.maximumHeight: 38
            visible: height > 0.5
            opacity: panel.showingDetails ? 1.0 : 0.0
            clip: true

            Behavior on Layout.preferredHeight {
                enabled: panel.animate
                NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
            }
            Behavior on opacity {
                enabled: panel.animate
                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
            }

            Rectangle {
                id: filterTrack
                anchors.fill: parent
                radius: 11
                color: panel.darkTheme
                    ? panel.withAlpha("#ffffff", 0.055)
                    : panel.withAlpha("#0f172a", 0.055)
                border.width: 1
                border.color: panel.theme.border

                readonly property var filterKeys: ["all", "incomplete", "completed", "failed", "canceled"]
                readonly property int activeIndex: Math.max(0, filterKeys.indexOf(panel.vm.transferDetailFilter))
                readonly property real innerWidth: Math.max(0, width - 6)
                readonly property real segmentWidth: innerWidth / filterKeys.length

                // Single floating sliding pill thumb (OptionSegmentedControl pattern)
                Rectangle {
                    y: 3
                    height: Math.max(0, filterTrack.height - 6)
                    width: Math.max(0, filterTrack.segmentWidth - 2)
                    x: 4 + filterTrack.activeIndex * filterTrack.segmentWidth
                    radius: 8
                    color: panel.darkTheme ? panel.theme.elevatedHover : "#ffffff"
                    border.width: 1
                    border.color: panel.darkTheme
                        ? panel.withAlpha("#ffffff", 0.14)
                        : panel.withAlpha("#0f172a", 0.10)

                    Behavior on x {
                        enabled: panel.animate
                        NumberAnimation { duration: 210; easing.type: Easing.OutCubic }
                    }
                }

                Row {
                    anchors.fill: parent
                    anchors.margins: 3

                    Repeater {
                        model: filterTrack.filterKeys

                        delegate: Button {
                            id: segBtn
                            required property string modelData
                            required property int index
                            readonly property bool selected: panel.vm.transferDetailFilter === modelData
                            width: filterTrack.segmentWidth
                            height: filterTrack.height - 6
                            padding: 0
                            hoverEnabled: true
                            text: panel.filterLabel(modelData)
                            onClicked: panel.vm.transferDetailFilter = modelData

                            background: Rectangle {
                                radius: 8
                                color: panel.theme.elevatedHover
                                opacity: segBtn.hovered && !segBtn.selected ? 0.55 : 0.0
                                Behavior on opacity {
                                    enabled: panel.animate
                                    NumberAnimation { duration: 110 }
                                }
                            }

                            contentItem: Label {
                                text: segBtn.text
                                color: segBtn.selected ? panel.accentColor : panel.theme.text
                                font.pixelSize: 12
                                font.weight: segBtn.selected ? Font.DemiBold : Font.Medium
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                                Behavior on color {
                                    enabled: panel.animate
                                    ColorAnimation { duration: 130 }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ==================== TRANSFER CARDS MASTER / DETAIL STAGE ====================
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            Layout.preferredHeight: 1
            clip: true

            Component {
                id: appleTransferCardDelegate

                Rectangle {
                    id: taskCard
                    required property string taskId
                    required property string title
                    required property string direction
                    required property string status
                    required property string detail
                    required property string target
                    required property double bytesDone
                    required property double bytesTotal
                    required property double bytesPerSecond
                    required property double averageBytesPerSecond
                    required property double bytesRemaining
                    required property double progress
                    required property int fileCount
                    required property int completedFileCount
                    required property bool isGroup
                    required property bool cancellable
                    required property bool canPause
                    required property bool canResume
                    required property bool retryable

                    property bool collapsingToZero: false
                    readonly property bool isRunning: status === "running"
                    readonly property bool isDone: status === "done"
                    readonly property bool isFailed: status === "failed"
                    readonly property bool cardHovered: cardHoverHandler.hovered

                    onIsDoneChanged: {
                        if (isDone && panel.animate) {
                            doneIconPop.restart()
                        }
                    }

                    function statusText() {
                        switch (status) {
                        case "queued": return panel.t("transfers.statusQueued")
                        case "running":
                            if (direction === "upload") return panel.t("transfers.statusUploading")
                            if (direction === "mkdir") return panel.t("transfers.statusCreatingFolder")
                            return panel.t("transfers.statusRunning")
                        case "retrying": return panel.t("transfers.statusRetrying")
                        case "paused": return panel.t("transfers.statusPaused")
                        case "done": return panel.t("transfers.statusDone")
                        case "failed": return panel.t("transfers.statusFailed")
                        case "canceled": return panel.t("transfers.statusCanceled")
                        default: return status
                        }
                    }

                    function statusColor() {
                        switch (status) {
                        case "done": return panel.theme.success
                        case "failed": return panel.theme.danger
                        case "canceled": return panel.theme.subtle
                        case "running": return panel.accentColor
                        default: return panel.theme.warning
                        }
                    }

                    function localizedDetail() {
                        var text = detail || ""
                        switch (text) {
                        case "Waiting": return panel.t("transfers.detailWaiting")
                        case "Running": return panel.t("transfers.detailRunning")
                        case "Paused": return panel.t("transfers.detailPaused")
                        case "Canceled": return panel.t("transfers.detailCanceled")
                        default: break
                        }
                        var match = text.match(/^Retry attempt (\d+)\/(\d+)$/)
                        if (match) return panel.t("transfers.retryAttempt").arg(match[1]).arg(match[2])
                        match = text.match(/^Retrying in (\d+) s \(attempt (\d+)\/(\d+)\): ([\s\S]*)$/)
                        if (match) return panel.t("transfers.retryingIn").arg(match[1]).arg(match[2]).arg(match[3]).arg(match[4])
                        match = text.match(/^(\d+) \/ (\d+) files$/)
                        if (match) return panel.t("transfers.filesProgress").arg(match[1]).arg(match[2])
                        return text
                    }

                    function uploadStatusText() {
                        if (status !== "running") return localizedDetail()
                        if (bytesPerSecond > 0 && bytesRemaining > 0) {
                            var finish = new Date(Date.now() + bytesRemaining / bytesPerSecond * 1000)
                            return panel.t("transfers.finishAt").arg(Qt.formatTime(finish, "hh:mm"))
                        }
                        if (isGroup) {
                            return completedFileCount + " / " + fileCount + " " + panel.t("transfers.files")
                        }
                        return panel.t("transfers.unknown")
                    }

                    width: ListView.view ? ListView.view.width - 6 : 0
                    implicitHeight: isGroup ? 128 : 112
                    height: collapsingToZero ? 0 : implicitHeight
                    clip: true
                    radius: 14
                    color: (isGroup && cardHovered) ? panel.theme.elevatedHover : panel.theme.elevated
                    border.width: 1
                    border.color: (isGroup && cardHovered)
                        ? panel.withAlpha(panel.accentColor, 0.50)
                        : (isRunning
                            ? panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.28 : 0.22)
                            : panel.theme.border)

                    Behavior on height {
                        enabled: panel.animate
                        NumberAnimation { duration: 180; easing.type: Easing.InCubic }
                    }
                    Behavior on color {
                        enabled: panel.animate
                        ColorAnimation { duration: 120 }
                    }
                    Behavior on border.color {
                        enabled: panel.animate
                        ColorAnimation { duration: 140 }
                    }

                    // Soft top glass rim highlight inside each card
                    Rectangle {
                        z: -1
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.margins: 1
                        height: 28
                        radius: 13
                        gradient: Gradient {
                            GradientStop {
                                position: 0.0
                                color: panel.withAlpha("#ffffff", panel.darkTheme ? 0.032 : 0.42)
                            }
                            GradientStop { position: 1.0; color: "transparent" }
                        }
                    }

                    HoverHandler {
                        id: cardHoverHandler
                        cursorShape: taskCard.isGroup ? Qt.PointingHandCursor : Qt.ArrowCursor
                    }

                    TapHandler {
                        enabled: taskCard.isGroup
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: panel.vm.openTransferGroup(taskCard.taskId)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        anchors.topMargin: 11
                        anchors.bottomMargin: 11
                        spacing: 14

                        // 1. Apple Squircle Emblem with live directional float & breathing ring
                        Item {
                            Layout.preferredWidth: 44
                            Layout.preferredHeight: 44
                            Layout.alignment: Qt.AlignVCenter

                            // Breathing outer halo while actively transferring
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -3
                                radius: 15
                                visible: taskCard.isRunning
                                color: "transparent"
                                border.width: 1.5
                                border.color: panel.withAlpha(taskCard.statusColor(), 0.36)

                                SequentialAnimation on opacity {
                                    running: panel.animate && taskCard.isRunning
                                    loops: Animation.Infinite
                                    NumberAnimation { from: 0.90; to: 0.18; duration: 950; easing.type: Easing.InOutSine }
                                    NumberAnimation { from: 0.18; to: 0.90; duration: 950; easing.type: Easing.InOutSine }
                                }
                            }

                            Rectangle {
                                id: squircleBg
                                anchors.fill: parent
                                radius: 12
                                gradient: Gradient {
                                    GradientStop {
                                        position: 0.0
                                        color: panel.withAlpha(taskCard.statusColor(), panel.darkTheme ? 0.24 : 0.15)
                                    }
                                    GradientStop {
                                        position: 1.0
                                        color: panel.withAlpha(taskCard.statusColor(), panel.darkTheme ? 0.10 : 0.06)
                                    }
                                }
                                border.width: 1
                                border.color: panel.withAlpha(taskCard.statusColor(), panel.darkTheme ? 0.36 : 0.24)

                                TransferSvgGlyph {
                                    id: emblemGlyph
                                    anchors.centerIn: parent
                                    width: 20
                                    height: 20
                                    source: taskCard.isDone
                                        ? "qrc:/app/icons/glyphs/check.svg"
                                        : (taskCard.direction === "upload"
                                            ? "qrc:/app/icons/glyphs/webdav-upload.svg"
                                            : (taskCard.direction === "mkdir"
                                                ? "qrc:/app/icons/glyphs/plus.svg"
                                                : "qrc:/app/icons/glyphs/webdav-download.svg"))
                                    iconColor: taskCard.statusColor()

                                    SequentialAnimation on anchors.verticalCenterOffset {
                                        running: panel.animate && taskCard.isRunning && taskCard.direction !== "mkdir"
                                        loops: Animation.Infinite
                                        NumberAnimation {
                                            from: taskCard.direction === "upload" ? 1.8 : -1.8
                                            to: taskCard.direction === "upload" ? -1.8 : 1.8
                                            duration: 720
                                            easing.type: Easing.InOutSine
                                        }
                                        NumberAnimation {
                                            from: taskCard.direction === "upload" ? -1.8 : 1.8
                                            to: taskCard.direction === "upload" ? 1.8 : -1.8
                                            duration: 720
                                            easing.type: Easing.InOutSine
                                        }
                                    }
                                    onVisibleChanged: if (!taskCard.isRunning) anchors.verticalCenterOffset = 0

                                    SequentialAnimation {
                                        id: doneIconPop
                                        NumberAnimation { target: emblemGlyph; property: "scale"; from: 0.65; to: 1.16; duration: 110; easing.type: Easing.OutQuad }
                                        NumberAnimation { target: emblemGlyph; property: "scale"; from: 1.16; to: 1.0; duration: 150; easing.type: Easing.OutBack }
                                    }
                                }
                            }

                            // Folder group file-count pill badge with crisp card cutout border
                            Rectangle {
                                visible: taskCard.isGroup && taskCard.fileCount > 0
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.rightMargin: -5
                                anchors.bottomMargin: -4
                                width: Math.max(20, groupBadgeText.implicitWidth + 10)
                                height: 19
                                radius: 9.5
                                color: panel.accentColor
                                border.width: 2
                                border.color: taskCard.color

                                Label {
                                    id: groupBadgeText
                                    anchors.centerIn: parent
                                    text: String(taskCard.fileCount)
                                    color: "#ffffff"
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                            }
                        }

                        // 2. Central Information & Liquid Progress Bar
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: false
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 4

                            // Title + Status Capsule
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: false
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    text: taskCard.title
                                    color: panel.theme.text
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    Layout.preferredHeight: 22
                                    Layout.preferredWidth: statusPillRow.implicitWidth + 16
                                    radius: 11
                                    color: panel.withAlpha(taskCard.statusColor(), panel.darkTheme ? 0.16 : 0.10)
                                    border.width: 1
                                    border.color: panel.withAlpha(taskCard.statusColor(), panel.darkTheme ? 0.28 : 0.18)

                                    RowLayout {
                                        id: statusPillRow
                                        anchors.centerIn: parent
                                        spacing: 5

                                        Rectangle {
                                            Layout.preferredWidth: 5
                                            Layout.preferredHeight: 5
                                            radius: 2.5
                                            color: taskCard.statusColor()

                                            SequentialAnimation on opacity {
                                                running: panel.animate && (taskCard.status === "running" || taskCard.status === "retrying")
                                                loops: Animation.Infinite
                                                NumberAnimation { from: 1.0; to: 0.30; duration: 700; easing.type: Easing.InOutSine }
                                                NumberAnimation { from: 0.30; to: 1.0; duration: 700; easing.type: Easing.InOutSine }
                                            }
                                        }

                                        Label {
                                            text: taskCard.statusText()
                                            color: taskCard.statusColor()
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                }
                            }

                            // Subtitle / Path / Error Detail
                            Label {
                                Layout.fillWidth: true
                                text: taskCard.status === "failed" || taskCard.status === "retrying"
                                    ? taskCard.localizedDetail()
                                    : (taskCard.direction === "upload"
                                        ? taskCard.uploadStatusText()
                                        : (taskCard.direction === "mkdir" ? taskCard.localizedDetail() : taskCard.target))
                                color: taskCard.status === "failed"
                                    ? panel.theme.danger
                                    : (taskCard.status === "retrying" ? panel.theme.warning : panel.theme.muted)
                                font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }

                            // Apple Liquid Progress Bar with live traveling specular sheen
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: false
                                spacing: 10
                                visible: taskCard.direction !== "mkdir"

                                Rectangle {
                                    id: liquidTrack
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 6
                                    Layout.alignment: Qt.AlignVCenter
                                    radius: 3
                                    color: panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.09 : 0.075)
                                    clip: true

                                    Rectangle {
                                        id: liquidFill
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        width: Math.max(taskCard.isRunning ? 6 : 0,
                                            liquidTrack.width * Math.max(0, Math.min(1, taskCard.progress)))
                                        radius: 3
                                        clip: true

                                        gradient: Gradient {
                                            orientation: Gradient.Horizontal
                                            GradientStop { position: 0.0; color: panel.withAlpha(taskCard.statusColor(), 0.72) }
                                            GradientStop { position: 1.0; color: taskCard.statusColor() }
                                        }

                                        Behavior on width {
                                            enabled: panel.animate
                                            NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
                                        }

                                        // Traveling specular light shimmer across active progress fill
                                        Rectangle {
                                            id: progressSheen
                                            visible: taskCard.isRunning && liquidFill.width > 18
                                            y: 0
                                            height: parent.height
                                            width: Math.max(36, Math.min(96, liquidFill.width * 0.45))
                                            gradient: Gradient {
                                                orientation: Gradient.Horizontal
                                                GradientStop { position: 0.0; color: "#00ffffff" }
                                                GradientStop { position: 0.5; color: "#52ffffff" }
                                                GradientStop { position: 1.0; color: "#00ffffff" }
                                            }

                                            NumberAnimation on x {
                                                running: panel.animate && taskCard.isRunning && liquidFill.width > 18
                                                from: -progressSheen.width
                                                to: liquidFill.width
                                                duration: 1400
                                                loops: Animation.Infinite
                                                easing.type: Easing.InOutSine
                                            }
                                        }
                                    }
                                }

                                Label {
                                    Layout.preferredWidth: 38
                                    horizontalAlignment: Text.AlignRight
                                    text: Math.round(Math.max(0, Math.min(1, taskCard.progress)) * 100) + "%"
                                    color: taskCard.statusColor()
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                            }

                            // Clean Telemetry Footer Row
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: false
                                spacing: 8

                                Label {
                                    text: taskCard.isGroup
                                        ? (taskCard.completedFileCount + " / " + taskCard.fileCount + " " + panel.t("transfers.files"))
                                        : (taskCard.bytesTotal > 0
                                            ? (panel.formatBytes(taskCard.bytesDone) + " / " + panel.formatBytes(taskCard.bytesTotal))
                                            : taskCard.localizedDetail())
                                    color: panel.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }

                                Label {
                                    visible: taskCard.isGroup && taskCard.bytesTotal >= 0
                                    text: "·  " + panel.formatBytes(taskCard.bytesDone) + " / " + panel.formatBytes(taskCard.bytesTotal)
                                    color: panel.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }

                                Label {
                                    visible: taskCard.isGroup && taskCard.averageBytesPerSecond > 0
                                    text: "·  " + panel.t("transfers.averageSpeed") + " " + panel.formatBytes(taskCard.averageBytesPerSecond) + "/s"
                                    color: panel.theme.muted
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }

                                Item { Layout.fillWidth: true }

                                // Live speed badge on active rows
                                Rectangle {
                                    visible: taskCard.isRunning && taskCard.bytesPerSecond > 0
                                    Layout.preferredHeight: 19
                                    Layout.preferredWidth: liveSpeedLabel.implicitWidth + 12
                                    radius: 9.5
                                    color: panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.14 : 0.08)

                                    Label {
                                        id: liveSpeedLabel
                                        anchors.centerIn: parent
                                        text: (taskCard.direction === "upload" ? "\u2191 " : "\u2193 ")
                                            + panel.formatBytes(taskCard.bytesPerSecond) + "/s"
                                        color: panel.accentColor
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }

                        // 3. Right Circular Vector Controls + Animated Group Chevron
                        ColumnLayout {
                            visible: taskCard.isGroup
                                || taskCard.retryable
                                || taskCard.canPause
                                || taskCard.canResume
                                || (taskCard.cancellable && taskCard.status !== "done" && taskCard.status !== "canceled")
                            Layout.fillHeight: taskCard.isGroup
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 4

                            RowLayout {
                                Layout.fillHeight: false
                                Layout.alignment: taskCard.isGroup
                                    ? (Qt.AlignTop | Qt.AlignRight)
                                    : (Qt.AlignVCenter | Qt.AlignRight)
                                spacing: 6

                                // Retry circular button
                                Button {
                                    id: retryBtn
                                    visible: taskCard.retryable
                                    implicitWidth: 30
                                    implicitHeight: 30
                                    padding: 0
                                    hoverEnabled: true
                                    scale: down ? 0.90 : 1.0
                                    readonly property string tip: taskCard.isGroup
                                        ? panel.t("transfers.retryTask")
                                        : (taskCard.direction === "upload"
                                            ? panel.t("transfers.retryUpload")
                                            : panel.t("transfers.retryFile"))
                                    Accessible.name: tip
                                    ToolTip.visible: hovered
                                    ToolTip.text: tip
                                    onClicked: panel.vm.retryTransfer(taskCard.taskId)

                                    Behavior on scale { enabled: panel.animate; NumberAnimation { duration: 90 } }

                                    background: Rectangle {
                                        radius: 15
                                        color: retryBtn.hovered
                                            ? panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.22 : 0.13)
                                            : panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.06 : 0.05)
                                        border.width: 1
                                        border.color: retryBtn.hovered
                                            ? panel.withAlpha(panel.accentColor, 0.40) : "transparent"
                                        Behavior on color { enabled: panel.animate; ColorAnimation { duration: 110 } }
                                    }

                                    contentItem: Item {
                                        TransferCanvasIcon {
                                            anchors.centerIn: parent
                                            width: 14
                                            height: 14
                                            kind: "retry"
                                            iconColor: retryBtn.hovered ? panel.accentColor : panel.theme.text
                                            rotation: retryBtn.hovered ? 40 : 0
                                            Behavior on rotation {
                                                enabled: panel.animate
                                                NumberAnimation { duration: 170; easing.type: Easing.OutCubic }
                                            }
                                        }
                                    }
                                }

                                // Pause / Resume circular button
                                Button {
                                    id: pauseResumeBtn
                                    visible: taskCard.canPause || taskCard.canResume
                                    implicitWidth: 30
                                    implicitHeight: 30
                                    padding: 0
                                    hoverEnabled: true
                                    scale: down ? 0.90 : 1.0
                                    readonly property string tip: taskCard.direction === "upload"
                                        ? (taskCard.canResume ? panel.t("transfers.resumeUpload") : panel.t("transfers.pauseUpload"))
                                        : (taskCard.canResume ? panel.t("transfers.resume") : panel.t("transfers.pause"))
                                    Accessible.name: tip
                                    ToolTip.visible: hovered
                                    ToolTip.text: tip
                                    onClicked: taskCard.canResume
                                        ? panel.vm.resumeTransfer(taskCard.taskId)
                                        : panel.vm.pauseTransfer(taskCard.taskId)

                                    Behavior on scale { enabled: panel.animate; NumberAnimation { duration: 90 } }

                                    background: Rectangle {
                                        radius: 15
                                        color: pauseResumeBtn.hovered
                                            ? panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.22 : 0.13)
                                            : panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.06 : 0.05)
                                        border.width: 1
                                        border.color: pauseResumeBtn.hovered
                                            ? panel.withAlpha(panel.accentColor, 0.40) : "transparent"
                                        Behavior on color { enabled: panel.animate; ColorAnimation { duration: 110 } }
                                    }

                                    contentItem: Item {
                                        TransferCanvasIcon {
                                            anchors.centerIn: parent
                                            width: 13
                                            height: 13
                                            kind: taskCard.canResume ? "play" : "pause"
                                            iconColor: pauseResumeBtn.hovered ? panel.accentColor : panel.theme.text
                                        }
                                    }
                                }

                                // Cancel circular button (soft danger tint on hover)
                                Button {
                                    id: cancelBtn
                                    visible: taskCard.cancellable
                                        && taskCard.status !== "done"
                                        && taskCard.status !== "canceled"
                                    implicitWidth: 30
                                    implicitHeight: 30
                                    padding: 0
                                    hoverEnabled: true
                                    scale: down ? 0.90 : 1.0
                                    readonly property string tip: taskCard.isGroup
                                        ? panel.t("transfers.cancelTask")
                                        : (taskCard.direction === "upload"
                                            ? panel.t("transfers.cancelUpload")
                                            : panel.t("transfers.cancelFile"))
                                    Accessible.name: tip
                                    ToolTip.visible: hovered
                                    ToolTip.text: tip
                                    onClicked: panel.vm.cancelTransfer(taskCard.taskId)

                                    Behavior on scale { enabled: panel.animate; NumberAnimation { duration: 90 } }

                                    background: Rectangle {
                                        radius: 15
                                        color: cancelBtn.hovered
                                            ? panel.withAlpha(panel.theme.danger, panel.darkTheme ? 0.22 : 0.13)
                                            : panel.withAlpha(panel.theme.text, panel.darkTheme ? 0.06 : 0.05)
                                        border.width: 1
                                        border.color: cancelBtn.hovered
                                            ? panel.withAlpha(panel.theme.danger, 0.42) : "transparent"
                                        Behavior on color { enabled: panel.animate; ColorAnimation { duration: 110 } }
                                    }

                                    contentItem: Item {
                                        TransferCanvasIcon {
                                            anchors.centerIn: parent
                                            width: 12
                                            height: 12
                                            kind: "close"
                                            iconColor: cancelBtn.hovered ? panel.theme.danger : panel.theme.muted
                                        }
                                    }
                                }
                            }

                            Item {
                                visible: taskCard.isGroup
                                Layout.fillHeight: true
                            }

                            // Smooth sliding group-details chevron
                            Item {
                                visible: taskCard.isGroup
                                Layout.alignment: Qt.AlignRight | Qt.AlignBottom
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 20

                                TransferCanvasIcon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    x: taskCard.cardHovered ? 6 : 3
                                    width: 14
                                    height: 14
                                    kind: "chevronRight"
                                    iconColor: taskCard.cardHovered ? panel.accentColor : panel.theme.muted

                                    Behavior on x {
                                        enabled: panel.animate
                                        NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Master top-level tasks list
            ListView {
                id: mainListView
                width: parent.width
                height: parent.height
                x: panel.showingDetails ? -Math.round(width * 0.28) : 0
                opacity: panel.showingDetails ? 0.0 : 1.0
                enabled: !panel.showingDetails
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 10
                reuseItems: false
                cacheBuffer: 280
                bottomMargin: panel.listBottomMargin
                model: panel.vm.transferTasks
                delegate: appleTransferCardDelegate
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                add: Transition {
                    NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 190; easing.type: Easing.OutCubic }
                }
                remove: Transition {
                    SequentialAnimation {
                        PropertyAction { property: "collapsingToZero"; value: true }
                        NumberAnimation { property: "opacity"; to: 0.0; duration: 130 }
                        PauseAnimation { duration: 180 }
                    }
                }
                removeDisplaced: Transition {
                    NumberAnimation { property: "y"; duration: 250; easing.type: Easing.OutCubic }
                }

                Behavior on x {
                    enabled: panel.animate
                    NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
                }
                Behavior on opacity {
                    enabled: panel.animate
                    NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                }
            }

            // Group child tasks detail list
            ListView {
                id: detailListView
                width: parent.width
                height: parent.height
                x: panel.showingDetails ? 0 : Math.round(width * 0.35)
                opacity: panel.showingDetails ? 1.0 : 0.0
                enabled: panel.showingDetails
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 10
                reuseItems: true
                cacheBuffer: 280
                bottomMargin: panel.listBottomMargin
                model: panel.vm.transferDetailTasks
                delegate: appleTransferCardDelegate
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                Behavior on x {
                    enabled: panel.animate
                    NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
                }
                Behavior on opacity {
                    enabled: panel.animate
                    NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                }
            }

            // Apple Squircle Empty State with optional quick upload pills
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 380)
                visible: panel.visibleModel.count === 0
                opacity: visible ? 1.0 : 0.0
                spacing: 12

                Behavior on opacity {
                    enabled: panel.animate
                    NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                }

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 68
                    Layout.preferredHeight: 68
                    radius: 19
                    gradient: Gradient {
                        GradientStop {
                            position: 0.0
                            color: panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.22 : 0.14)
                        }
                        GradientStop {
                            position: 1.0
                            color: panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.07 : 0.04)
                        }
                    }
                    border.width: 1
                    border.color: panel.withAlpha(panel.accentColor, panel.darkTheme ? 0.30 : 0.20)

                    TransferSvgGlyph {
                        anchors.centerIn: parent
                        width: 30
                        height: 30
                        source: "qrc:/app/icons/glyphs/webdav-transfer.svg"
                        iconColor: panel.accentColor
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    spacing: 5

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: panel.showingDetails
                            ? (panel.vm.transferDetailFilter === "all"
                                ? panel.t("transfers.emptyDetails")
                                : panel.t("transfers.emptyFiltered"))
                            : panel.t("transfers.empty")
                        color: panel.theme.text
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: panel.showingDetails
                            ? (panel.vm.transferDetailFilter === "all"
                                ? panel.t("transfers.detailsSubtitle")
                                : panel.t("transfers.emptyFilteredHint"))
                            : panel.t("transfers.emptyHint")
                        color: panel.theme.muted
                        font.pixelSize: 13
                    }
                }

                RowLayout {
                    visible: panel.allowQuickUpload && !panel.showingDetails
                    Layout.fillHeight: false
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    spacing: 10

                    TransferCapsuleButton {
                        primary: true
                        svgIcon: "qrc:/app/icons/glyphs/webdav-upload.svg"
                        text: panel.t("webdav.uploadFiles")
                        enabled: !panel.vm.webDavUploadPreparing
                        onClicked: panel.vm.chooseWebDavUploadFiles()
                    }

                    TransferCapsuleButton {
                        svgIcon: "qrc:/app/icons/glyphs/webdav-folder.svg"
                        text: panel.t("webdav.uploadFolder")
                        enabled: !panel.vm.webDavUploadPreparing
                        onClicked: panel.vm.chooseWebDavUploadFolder()
                    }
                }
            }
        }
    }
}
