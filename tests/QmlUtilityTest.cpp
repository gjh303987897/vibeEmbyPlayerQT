#include "app/ThemeSnapshotController.h"
#include "app/FileDialogController.h"
#include "player/MpvVideoItem.h"
#include "player/AutomaticVideoOutputSelector.h"
#include "player/D3D11AdapterPreference.h"
#include "player/PlaybackFrameDropMonitor.h"
#include "utils/SystemPerformanceMonitor.h"
#include "NativeFileDialogTestHelpers.h"
#include <QQmlComponent>
#include <optional>
#include <vector>
#include <QQmlEngine>
#include <QQmlContext>
#include <QJSValue>
#include <QImage>
#include <QBuffer>
#include <QQuickWindow>
#include <QQuickItem>
#include <QSignalSpy>
#include <QPointer>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QProcess>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTcpServer>
#include <QTcpSocket>
#include <algorithm>
#include <QtTest>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

class QmlUtilityTest final : public QObject {
    Q_OBJECT
private:
    QUrl source(const QString& name) { return QUrl::fromLocalFile(QStringLiteral(VIBEPLAYER_SOURCE_DIR) + "/qml/" + name); }
private slots:
    void detectsOnlySustainedOutputDrops()
    {
        PlaybackFrameDropMonitor monitor;
        QVERIFY(!monitor.sample(0, 1000));
        QVERIFY(!monitor.sample(60, 1000));
        QVERIFY(!monitor.sample(60, 1000));
        QVERIFY(!monitor.sample(70, 1000));
        QVERIFY(!monitor.sample(80, 1000));
        QVERIFY(monitor.sample(90, 1000));

        monitor.reset();
        QVERIFY(!monitor.sample(90, 1000));
        QVERIFY(!monitor.sample(100, 1000));
        QVERIFY(!monitor.sample(500, 4000));
        QVERIFY(!monitor.sample(510, 1000));
        QVERIFY(!monitor.sample(520, 1000));
        QVERIFY(!monitor.sample(0, 1000));
        QVERIFY(!monitor.sample(10, 1000));
        QVERIFY(!monitor.sample(20, 1000));
        QVERIFY(monitor.sample(30, 1000));
    }

    void computesSystemPerformanceMetrics()
    {
        // CPU delta computation (normal, bounds, and counter wraps).
        const auto normal = SystemPerformanceMonitor::computeCpuPercent(100, 200, 175, 300);
        QVERIFY(normal.has_value());
        QCOMPARE(*normal, 25.0);

        const auto idle = SystemPerformanceMonitor::computeCpuPercent(100, 200, 200, 300);
        QVERIFY(idle.has_value());
        QCOMPARE(*idle, 0.0);

        const auto busy = SystemPerformanceMonitor::computeCpuPercent(100, 200, 100, 300);
        QVERIFY(busy.has_value());
        QCOMPARE(*busy, 100.0);

        QVERIFY(!SystemPerformanceMonitor::computeCpuPercent(100, 200, 100, 200).has_value());
        QVERIFY(!SystemPerformanceMonitor::computeCpuPercent(100, 300, 100, 200).has_value());
        QVERIFY(!SystemPerformanceMonitor::computeCpuPercent(120, 200, 100, 300).has_value());

        // Windows PDH GPU engine aggregation: sum per hardware engine across PIDs, take max across engines.
        const std::vector<std::pair<QString, double>> emptyInstances;
        QCOMPARE(SystemPerformanceMonitor::aggregateWindowsGpuInstances(emptyInstances), -1.0);

        const std::vector<std::pair<QString, double>> gpuInstances {
            { QStringLiteral("pid_100_luid_0x00000000_0x00010000_phys_0_eng_0_engtype_3D"), 14.5 },
            { QStringLiteral("pid_200_luid_0x00000000_0x00010000_phys_0_eng_0_engtype_3D"), 18.0 },
            { QStringLiteral("pid_100_luid_0x00000000_0x00010000_phys_0_eng_1_engtype_VideoDecode"), 46.25 },
            { QStringLiteral("pid_300_luid_0x00000000_0x00010000_phys_0_eng_2_engtype_Copy"), 0.0 },
        };
        QCOMPARE(SystemPerformanceMonitor::aggregateWindowsGpuInstances(gpuInstances), 46.25);

        const std::vector<std::pair<QString, double>> clampedInstances {
            { QStringLiteral("pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D"), 70.0 },
            { QStringLiteral("pid_2_luid_0x0_0x1_phys_0_eng_0_engtype_3D"), 55.0 },
        };
        QCOMPARE(SystemPerformanceMonitor::aggregateWindowsGpuInstances(clampedInstances), 100.0);

        const std::vector<std::pair<QString, double>> allZeroInstances {
            { QStringLiteral("pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D"), 0.0 },
        };
        QCOMPARE(SystemPerformanceMonitor::aggregateWindowsGpuInstances(allZeroInstances), 0.0);

        // Linux /proc/stat aggregate cpu line parsing.
        const auto parsed = SystemPerformanceMonitor::parseLinuxProcStatCpuLine(
            u"cpu  1000 50 250 8000 200 10 20 0 0 0");
        QVERIFY(parsed.has_value());
        QCOMPARE(parsed->first, std::uint64_t { 8200 });  // idle + iowait
        QCOMPARE(parsed->second, std::uint64_t { 9530 }); // sum of first 8 fields
        QVERIFY(!SystemPerformanceMonitor::parseLinuxProcStatCpuLine(u"cpu0 100 0 50 800").has_value());
        QVERIFY(!SystemPerformanceMonitor::parseLinuxProcStatCpuLine(u"intr 123 456").has_value());
        QVERIFY(!SystemPerformanceMonitor::parseLinuxProcStatCpuLine(u"cpu 100 bad 50 800").has_value());

        // Live worker thread smoke test: inactive starts at -1, enabling CPU yields [0, 100], disabling resets.
        SystemPerformanceMonitor liveMonitor;
        QCOMPARE(liveMonitor.cpuUsagePercent(), -1.0);
        QCOMPARE(liveMonitor.gpuUsagePercent(), -1.0);
        liveMonitor.setSampleCpu(true);
        liveMonitor.setSampleGpu(true);
        liveMonitor.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(liveMonitor.cpuUsagePercent() >= 0.0 && liveMonitor.cpuUsagePercent() <= 100.0, 3500);
        liveMonitor.setActive(false);
        QCOMPARE(liveMonitor.cpuUsagePercent(), -1.0);
        QCOMPARE(liveMonitor.gpuUsagePercent(), -1.0);
    }

    void automaticVideoOutputKeepsTheSmootherApi()
    {
        using Decision = AutomaticVideoOutputSelector::Decision;
        // Feeds one-second samples of a cumulative counter.
        const auto feed = [](AutomaticVideoOutputSelector& selector, std::int64_t& count, int seconds, int perSecond) {
            auto last = Decision::None;
            for (int second = 0; second < seconds && last == Decision::None; ++second) {
                count += perSecond;
                last = selector.sample(count, 1000);
            }
            return last;
        };

        // D3D11 on the iGPU: ~50 drops/s -> try Vulkan, Vulkan drops 0 -> keep.
        AutomaticVideoOutputSelector selector;
        std::int64_t count = 0;
        QCOMPARE(selector.sample(count, 1000), Decision::None);
        QCOMPARE(feed(selector, count, 10, 50), Decision::TryAlternative);
        QVERIFY(selector.trialActive());
        QCOMPARE(selector.baselineDropsPerSecond(), 50.0);
        // The new video output restarts the counter; pauses do not count.
        count = 0;
        QCOMPARE(selector.sample(count, 1000), Decision::None);
        selector.interrupt();
        QCOMPARE(selector.sample(count, 1000), Decision::None);
        QCOMPARE(feed(selector, count, 20, 0), Decision::KeepAlternative);
        QVERIFY(selector.settled());
        QCOMPARE(feed(selector, count, 10, 60), Decision::None);

        // Alternative is just as bad: rejected early, after 3 s of trial.
        selector.reset();
        count = 0;
        selector.sample(count, 1000);
        QCOMPARE(feed(selector, count, 10, 40), Decision::TryAlternative);
        count = 0;
        selector.sample(count, 1000);
        QCOMPARE(feed(selector, count, 3, 45), Decision::ReturnToOriginal);
        QVERIFY(selector.settled());

        // Somewhat better but not by half: back to the original after the trial.
        selector.reset();
        count = 0;
        selector.sample(count, 1000);
        QCOMPARE(feed(selector, count, 10, 40), Decision::TryAlternative);
        count = 0;
        selector.sample(count, 1000);
        QCOMPARE(feed(selector, count, 7, 30), Decision::None);
        QCOMPARE(feed(selector, count, 1, 30), Decision::ReturnToOriginal);

        // Occasional drops never trigger a switch.
        selector.reset();
        count = 0;
        selector.sample(count, 1000);
        QCOMPARE(feed(selector, count, 60, 2), Decision::None);
        QVERIFY(!selector.trialActive());

        // Interruptions break the streak of bad samples.
        selector.reset();
        count = 0;
        selector.sample(count, 1000);
        QCOMPARE(feed(selector, count, 2, 50), Decision::None);
        selector.interrupt();
        selector.sample(count, 1000);
        QCOMPARE(feed(selector, count, 2, 50), Decision::None);
        QCOMPARE(feed(selector, count, 1, 50), Decision::TryAlternative);

        // Memory is bound to the hardware signature.
        const auto memory = encodeVideoOutputMemory(QStringLiteral("abc123"), QStringLiteral("vulkan"));
        QCOMPARE(memory, QStringLiteral("v1;abc123;vulkan"));
        QCOMPARE(learnedVideoOutputApi(memory, u"abc123"), QStringLiteral("vulkan"));
        QVERIFY(learnedVideoOutputApi(memory, u"other").isEmpty());
        QVERIFY(learnedVideoOutputApi(memory, u"").isEmpty());
        QVERIFY(learnedVideoOutputApi(u"v1;abc123;opengl", u"abc123").isEmpty());
        QVERIFY(learnedVideoOutputApi(u"garbage", u"abc123").isEmpty());
        QVERIFY(encodeVideoOutputMemory({}, QStringLiteral("vulkan")).isEmpty());
        QVERIFY(encodeVideoOutputMemory(QStringLiteral("abc123"), QStringLiteral("opengl")).isEmpty());
        QCOMPARE(gpuApiPriorityList(u"vulkan"), QByteArrayLiteral("vulkan,d3d11,opengl"));
        QCOMPARE(gpuApiPriorityList(u"d3d11"), QByteArrayLiteral("d3d11,vulkan,opengl"));
        QVERIFY(gpuApiPriorityList(u"").isEmpty());
        QCOMPARE(videoOutputApiForContext(u"winvk"), QStringLiteral("vulkan"));
        QCOMPARE(videoOutputApiForContext(u"d3d11"), QStringLiteral("d3d11"));
        QVERIFY(videoOutputApiForContext(u"angle").isEmpty());
    }

    void selectsHighPerformanceD3D11Adapter()
    {
        const GraphicsAdapterInfo intel { QStringLiteral("Intel(R) UHD Graphics"), 0x10, false };
        const GraphicsAdapterInfo nvidia { QStringLiteral("NVIDIA GeForce RTX 4060 Laptop GPU"), 0x20, false };
        const GraphicsAdapterInfo warp { QStringLiteral("Microsoft Basic Render Driver"), 0x30, true };
        const std::vector hybrid { intel, nvidia, warp };
        constexpr auto unspecified = WindowsGpuPreference::Unspecified;

        // Hybrid laptop: mpv's default is the iGPU, so the dGPU is requested.
        QCOMPARE(d3d11AdapterOverride(hybrid, nvidia, unspecified).value_or(QString()), nvidia.description);
        // The user explicitly chose "Power saving" in Windows Settings.
        QVERIFY(!d3d11AdapterOverride(hybrid, nvidia, WindowsGpuPreference::PowerSaving));
        // Default adapter is already the high-performance one.
        const std::vector dgpuFirst { nvidia, intel };
        QVERIFY(!d3d11AdapterOverride(dgpuFirst, nvidia, unspecified));
        QVERIFY(!d3d11AdapterOverride(std::vector { intel }, intel, unspecified));
        // No usable high-performance answer (old Windows, software adapter).
        QVERIFY(!d3d11AdapterOverride(hybrid, std::nullopt, unspecified));
        QVERIFY(!d3d11AdapterOverride(hybrid, warp, unspecified));
        QVERIFY(!d3d11AdapterOverride({}, nvidia, unspecified));
        // mpv's prefix match would hit an earlier adapter with the same name.
        const GraphicsAdapterInfo twin { nvidia.description, 0x40, false };
        QVERIFY(!d3d11AdapterOverride(std::vector { intel, twin, nvidia }, nvidia, unspecified));
        const GraphicsAdapterInfo longer { nvidia.description + QStringLiteral(" (Rev 2)"), 0x50, false };
        QVERIFY(!d3d11AdapterOverride(std::vector { intel, longer, nvidia }, nvidia, unspecified));

        QCOMPARE(parseWindowsGpuPreference(u"GpuPreference=1;"), WindowsGpuPreference::PowerSaving);
        QCOMPARE(parseWindowsGpuPreference(u"SwapEffectUpgradeEnable=1;GpuPreference=2;"),
                 WindowsGpuPreference::HighPerformance);
        QCOMPARE(parseWindowsGpuPreference(u"GpuPreference=0;"), WindowsGpuPreference::Unspecified);
        QCOMPARE(parseWindowsGpuPreference(u"SwapEffectUpgradeEnable=1;"), WindowsGpuPreference::Unspecified);
        QCOMPARE(parseWindowsGpuPreference(u""), WindowsGpuPreference::Unspecified);
    }

    void nativeHostPaintsOpaqueWhileLoading()
    {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows") QSKIP("Requires the native Windows platform");
        QTcpServer endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        int requests = 0;
        connect(&endpoint, &QTcpServer::newConnection, &endpoint, [&] {
            while (auto* socket = endpoint.nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                    socket->readAll();
                    ++requests; // Deliberately withhold the response/first video frame.
                });
            }
        });
        QQuickWindow window;
        window.setColor(Qt::black);
        window.resize(320, 180);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        MpvVideoItem item;
        item.setSize(QSizeF(320, 180));
        item.setParentItem(window.contentItem());
        item.setSource(QUrl(QString("http://127.0.0.1:%1/loading.mp4").arg(endpoint.serverPort())));
        QTRY_VERIFY(requests > 0);
        QVERIFY(item.loading());
        HWND host = nullptr;
        EnumChildWindows(reinterpret_cast<HWND>(window.winId()), [](HWND child, LPARAM data) -> BOOL {
            wchar_t name[128] {};
            GetClassNameW(child, name, 128);
            if (QString::fromWCharArray(name) != "VibePlayerMpvHostWindow") return TRUE;
            *reinterpret_cast<HWND*>(data) = child;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&host));
        QVERIFY(host);
        QVERIFY(IsWindowVisible(host));
        // Render the real HWND's erase request into a sentinel-filled surface.
        // Returning success without painting used to expose stale/desktop pixels.
        const auto dc = CreateCompatibleDC(nullptr);
        QVERIFY(dc);
        const auto releaseDc = qScopeGuard([&] { DeleteDC(dc); });
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = 64;
        info.bmiHeader.biHeight = -64;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* pixels = nullptr;
        const auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        QVERIFY(bitmap);
        const auto oldBitmap = SelectObject(dc, bitmap);
        const auto releaseBitmap = qScopeGuard([&] { SelectObject(dc, oldBitmap); DeleteObject(bitmap); });
        auto* colors = static_cast<QRgb*>(pixels);
        std::fill_n(colors, 64 * 64, qRgb(255, 0, 255));
        QVERIFY(SendMessageW(host, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc), 0) != 0);
        GdiFlush();
        for (const auto index : {0, 32 * 64 + 32, 64 * 64 - 1})
            QCOMPARE(colors[index] & 0x00ffffffu, 0u);
        item.stop();
        QVERIFY(!IsWindow(host));
#else
        QSKIP("Windows native host paint regression");
#endif
    }
    void nativePickerSurvivesVideoPlayback()
    {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows") QSKIP("Requires the native Windows platform");
        QTest::failOnWarning(QRegularExpression(".*Thread failed to finish.*"));
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("Requires FFmpeg to generate a local video fixture");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto video = temporary.filePath("native-picker.mp4");
        QProcess generator;
        generator.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25",
            "-t", "3", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-y", video});
        QVERIFY(generator.waitForFinished(15000));
        QCOMPARE(generator.exitCode(), 0);
        QQuickWindow window;
        window.resize(640, 360);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        FileDialogController picker;
        picker.attachWindow(&window);
        const auto checkPicker = [&]() {
            int completions = 0;
            const auto title = QStringLiteral("Automatic native picker check (closes shortly)");
            picker.openFile(title, temporary.path(), "Videos (*.mp4)",
                [&](const QString&) { ++completions; });
            QTRY_VERIFY(nativeFileDialogVisible(title));
            QTest::qWait(800);
            const auto remainedOpen = picker.isOpen();
            picker.cancel();
            QTRY_COMPARE(completions, 1);
            QVERIFY2(remainedOpen, "Native picker rejected itself before cancellation");
        };
        checkPicker();
        MpvVideoItem item;
        item.setSize(QSizeF(640, 360));
        item.setParentItem(window.contentItem());
        item.setSource(QUrl::fromLocalFile(video));
        QTRY_VERIFY(item.position() > 0.1);
        item.stop();
        checkPicker();
        QTest::qWait(1200); // Exercise both native helpers' deferred cleanup.
#else
        QSKIP("Windows native picker integration");
#endif
    }
    void nativeHostMovesToTheNewWindow()
    {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows") QSKIP("Requires the native Windows platform");
        const auto host = [](QQuickWindow& window) {
            HWND result = nullptr;
            EnumChildWindows(reinterpret_cast<HWND>(window.winId()), [](HWND child, LPARAM data) -> BOOL {
                wchar_t name[128] {};
                GetClassNameW(child, name, 128);
                if (QString::fromWCharArray(name) == "VibePlayerMpvHostWindow") {
                    *reinterpret_cast<HWND*>(data) = child;
                    return FALSE;
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&result));
            return result;
        };
        QQuickWindow first, second;
        first.resize(200,200); second.resize(200,200);
        first.show(); second.show();
        MpvVideoItem item;
        item.setSize(QSizeF(100,100));
        item.setParentItem(first.contentItem());
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        item.setSource(QUrl::fromLocalFile(temporary.filePath("nonexistent.mp4")));
        QTRY_VERIFY(host(first));
        const auto original = host(first);
        // Exercise recovery when an existing native host has lost its parent.
        SetLastError(ERROR_SUCCESS);
        QVERIFY(SetParent(original, nullptr) || GetLastError() == ERROR_SUCCESS);
        item.play();
        QTRY_COMPARE(GetParent(original), reinterpret_cast<HWND>(first.winId()));
        item.setParentItem(second.contentItem());
        QTRY_VERIFY(host(second));
        const auto moved = host(second);
        QCOMPARE(GetParent(moved), reinterpret_cast<HWND>(second.winId()));
        // Qt can detach the item before attaching it, destroying and recreating
        // the native host. Both paths must release ownership by the old window.
        if (moved != original) QVERIFY(!IsWindow(original));
        QVERIFY(!host(first));
        item.stop();
#else
        QSKIP("Windows HWND test; other native platforms require their own runtime acceptance");
#endif
    }
    void debouncePreservesClosuresAndDestroysTimer()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine, source("BindingOptimizer.qml"));
        QScopedPointer<QObject> optimizer(component.create());
        QVERIFY2(optimizer, qPrintable(component.errorString()));
        engine.globalObject().setProperty("optimizer", engine.newQObject(optimizer.data()));
        auto result = engine.evaluate("var captured = 41; var fired = 0; optimizer.debounce(function() { fired = captured + 1; }, 10)");
        QVERIFY(!result.isError());
        QPointer<QObject> timer = result.toQObject();
        QVERIFY(timer);
        QTRY_COMPARE(engine.globalObject().property("fired").toInt(), 42);
        QTRY_VERIFY(timer.isNull());
    }
    void workerDropsStaleRepliesAndRejectsExecutableFilters()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine, source("DataProcessManager.qml"));
        QScopedPointer<QObject> manager(component.create());
        QVERIFY2(manager, qPrintable(component.errorString()));
        engine.globalObject().setProperty("manager", engine.newQObject(manager.data()));
        const auto result = engine.evaluate("var names = []; manager.filterCompleted.connect(function(items) { names.push(items[0].name); }); "
            "manager.filter([{name:'old',type:'video'}], 'type', 'video'); "
            "manager.filter([{name:'new',type:'video'}], 'type', 'video');");
        QVERIFY(!result.isError());
        QTRY_COMPARE(engine.globalObject().property("names").property("length").toInt(), 1);
        QCOMPARE(engine.globalObject().property("names").property(0).toString(), QString("new"));
        QSignalSpy errors(manager.data(), SIGNAL(requestFailed(QString,QString)));
        QVERIFY(!engine.evaluate("manager.filter([{name:'new'}], 'custom', '(function() { return true; })')").isError());
        QTRY_COMPARE(errors.size(), 1);
        QVERIFY(errors.front().at(1).toString().contains("unsupported"));
    }
    void cachedImagesOutlivePreloadersAndAreEvicted()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine, source("ImageCacheManager.qml"));
        QScopedPointer<QObject> cache(component.create());
        QVERIFY2(cache, qPrintable(component.errorString()));
        QImage pixel(2, 2, QImage::Format_RGB32); pixel.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png); QVERIFY(buffer.open(QIODevice::WriteOnly)); QVERIFY(pixel.save(&buffer,"PNG"));
        const auto url = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
        QQmlComponent imageComponent(&engine);
        imageComponent.setData("import QtQuick; Image {}", QUrl());
        QScopedPointer<QObject> image(imageComponent.create());
        QVERIFY(image);
        image->setProperty("source", QUrl(url));
        QTRY_COMPARE(image->property("status").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(cache.data(), "addToCache", Q_ARG(QVariant,url), Q_ARG(QVariant,QVariant::fromValue(image.data()))));
        const auto entries = cache->property("imageCache").value<QJSValue>();
        QPointer<QObject> retained = entries.property(url).property("image").toQObject();
        QVERIFY(retained);
        QVERIFY(retained != image.data());
        image.reset();
        QVERIFY(retained);
        QVERIFY(QMetaObject::invokeMethod(cache.data(), "clearCache"));
        QTRY_VERIFY(retained.isNull());
        QVERIFY(cache->property("currentCacheSizeBytes").toInt() == 0);
    }
    void serviceCardSheenKeepsGradientAndRoundedClip()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine, source("ServiceCardSheen.qml"));
        QScopedPointer<QQuickItem> sheen(qobject_cast<QQuickItem*>(component.create()));
        QVERIFY2(sheen, qPrintable(component.errorString()));
        QQuickWindow window;
        window.setColor(Qt::black);
        window.resize(200, 120);
        sheen->setParentItem(window.contentItem());
        sheen->setSize(QSizeF(200, 120));
        QVERIFY(sheen->setProperty("cornerRadius", 14));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto useCanvas = window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
        QTRY_VERIFY(sheen->findChild<QObject*>(useCanvas ? "softwareSheen" : "shaderSheen"));

        const auto setBandCenter = [&](double center) {
            const auto span = sheen->width() + sheen->property("slant").toReal()
                + 4 * sheen->property("halfBandWidth").toReal();
            return sheen->setProperty("sweepPosition", (center + 50) / span);
        };
        const auto redAt = [&](int column, int row) {
            const auto image = window.grabWindow();
            if (image.isNull()) return -1;
            return image.pixelColor(column * image.width() / window.width(),
                                    row * image.height() / window.height()).red();
        };
        QVERIFY(setBandCenter(100));
        QTRY_VERIFY(redAt(100, 60) >= 35);
        QVERIFY(redAt(100, 60) <= 43);
        QVERIFY(redAt(115, 20) >= 10);
        QCOMPARE(redAt(115, 104), 0);
        QVERIFY(sheen->setProperty("peakOpacity", 0.20));
        QTRY_VERIFY(redAt(100, 60) >= 46);

        QVERIFY(setBandCenter(4));
        QTRY_VERIFY(redAt(4, 20) >= 40);
        QCOMPARE(redAt(4, 2), 0);
        QVERIFY(sheen->setProperty("sweepPosition", -1));
        QTRY_COMPARE(redAt(4, 20), 0);
    }
    void snapshotsPublishEncodedImagesAsynchronously()
    {
        QQuickWindow window;
        window.resize(300,200); window.setColor(Qt::red); window.show();
        QTest::qWait(100);
        ThemeSnapshotController controller;
        QSignalSpy ready(&controller, &ThemeSnapshotController::ready);
        QSignalSpy failed(&controller, &ThemeSnapshotController::failed);
        const auto token = controller.grabContent(window.contentItem());
        QVERIFY(token > 0);
        QVERIFY(ready.isEmpty());
        QTRY_VERIFY(!ready.isEmpty() || !failed.isEmpty());
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed.front().at(1).toString()));
        QCOMPARE(ready.front().at(0).toInt(), token);
        const auto path = ready.front().at(1).toUrl().toLocalFile();
        const QImage image(path);
        QVERIFY(!image.isNull());
        QVERIFY(image.pixelColor(0,0).red() > 200);
    }
};

QTEST_MAIN(QmlUtilityTest)
#include "QmlUtilityTest.moc"
