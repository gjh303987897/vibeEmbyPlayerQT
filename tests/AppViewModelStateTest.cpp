#include "viewmodels/AppViewModel.h"
#include "app/TrayController.h"
#include "app/ThemeSnapshotController.h"
#include "app/WindowAppearanceController.h"
#include <QMenu>
#ifdef Q_OS_MACOS
#include "app/MacMediaControls.h"
#include "app/WindowAppearanceControllerMac.h"
QVariantMap macNowPlayingSnapshot();
QStringList macVisibleMenuItems(QMenu* menu);
bool macOverlayAttachedAbove(QWindow* parent, QWindow* child);

static QAction* macTrayAction(QMenu* menu, const QString& text)
{
    menu->aboutToShow();
    for (auto* action : menu->actions()) {
        if (action->isVisible() && action->text() == text) return action;
    }
    return nullptr;
}
#endif
#include "player/MpvVideoItem.h"
#ifdef Q_OS_WIN
#include <QLabel>
#include <qt_windows.h>
#endif
#include "services/backup/TsslBackupArchive.h"
#include "services/credentials/CredentialStore.h"
#include "services/management/WorkflowSettings.h"
#include "NativeFileDialogTestHelpers.h"
#include "LocalTlsTestHelpers.h"
#include <QApplication>
#include <QBuffer>
#include <QCryptographicHash>
#include <QPainter>
#include <QFile>
#include <QFileDialog>
#include <QFontInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QQmlExpression>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QWheelEvent>
#include <QProcess>
#include <QStandardPaths>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QElapsedTimer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSettings>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QSemaphore>
#include <QScopeGuard>
#include <QUuid>
#include <QtTest>
#include <QtConcurrentRun>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QUrlQuery>
#include <algorithm>
#include <mutex>
#include <optional>

namespace {
// Main.qml opens a modal warning if the deferred startup FFmpeg probe finds no
// usable external binary. UI tests that exercise pointer/wheel delivery on hosts
// without FFmpeg (such as Windows CI runners) acknowledge that startup warning
// before Main.qml connects so the modal overlay never steals input events.
void suppressStartupFfmpegWarning(AppViewModel& vm)
{
    QObject::connect(&vm, &AppViewModel::ffmpegCapabilityChanged, &vm, [&vm]() {
        if (vm.ffmpegWarningVisible()) {
            vm.acknowledgeFfmpegWarning();
        }
    });
}

// AppViewModel constructs its TSSL store from QStandardPaths. A unique test
// application name keeps these fixtures separate from real application data.
class TsslViewModelProfile final {
public:
    TsslViewModelProfile()
        : m_originalName(QCoreApplication::applicationName()),
          m_testName(QStringLiteral("vibePlayerQT-tssl-vm-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
    {
        QCoreApplication::setApplicationName(m_testName);
        m_dataRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        QSettings sharedSettings(QSettings::IniFormat, QSettings::UserScope,
            QStringLiteral("vibePlayerQT"), QStringLiteral("vibePlayerQT"));
        for (const auto& key : keys()) m_savedSettings.insert(key, sharedSettings.value(key));
        sharedSettings.setValue(QStringLiteral("appearance/languageMode"), QStringLiteral("en_US"));
        sharedSettings.setValue(QStringLiteral("updates/automaticCheck"), false);
        sharedSettings.remove(QStringLiteral("tsslBackup/format"));
        sharedSettings.sync();
    }

    ~TsslViewModelProfile()
    {
        QSettings sharedSettings(QSettings::IniFormat, QSettings::UserScope,
            QStringLiteral("vibePlayerQT"), QStringLiteral("vibePlayerQT"));
        for (const auto& key : keys()) {
            if (m_savedSettings.value(key).isValid()) sharedSettings.setValue(key, m_savedSettings.value(key));
            else sharedSettings.remove(key);
        }
        sharedSettings.sync();
        // Remove only files in this uniquely named profile and then its empty
        // directories; never recursively remove a computed application path.
        if (QFileInfo(m_dataRoot).fileName() == m_testName) {
            const QDir packages(QDir(m_dataRoot).filePath(QStringLiteral("tssl")));
            for (const auto& name : packages.entryList(QDir::Files)) QFile::remove(packages.filePath(name));
            QDir(m_dataRoot).rmdir(QStringLiteral("tssl"));
            const QDir profile(m_dataRoot);
            for (const auto& name : profile.entryList(QDir::Files)) QFile::remove(profile.filePath(name));
            QDir().rmdir(m_dataRoot);
        }
        QCoreApplication::setApplicationName(m_originalName);
    }

    TsslStore store() const { return TsslStore(QDir(m_dataRoot).filePath(QStringLiteral("tssl"))); }

private:
    static QStringList keys()
    {
        return {QStringLiteral("tsslBackup/format"), QStringLiteral("tsslBackup/target"),
            QStringLiteral("tsslBackup/localPath"), QStringLiteral("appearance/languageMode"),
            QStringLiteral("updates/automaticCheck"), QStringLiteral("tsslBackup/webDavServiceId"),
            QStringLiteral("m3u8s/outputMode"), QStringLiteral("m3u8s/outputDirectory"),
            QStringLiteral("m3u8s/webDavServiceId"), QStringLiteral("m3u8s/webDavPath"),
            QStringLiteral("m3u8s/temporaryDirectory"), QStringLiteral("m3u8s/fallbackDirectory"),
            QStringLiteral("m3u8s/ffmpegExecutable"), QStringLiteral("m3u8s/containerFormat"),
            QStringLiteral("m3u8s/videoEncoding"), QStringLiteral("m3u8s/audioEncoding"),
            QStringLiteral("m3u8s/segmentDuration"), QStringLiteral("iptv/streamPreference")};
    }
    QString m_originalName;
    QString m_testName;
    QString m_dataRoot;
    QHash<QString, QVariant> m_savedSettings;
};

TsslPackage tsslFixture(char digest)
{
    return {.identifier = QByteArray(TsslPackage::identifierLength, 'A'),
        .rootManifestDigest = QByteArray(32, digest),
        .segmentKeys = {{QStringLiteral("segments/0001.ts"), QByteArray(32, 'C')}}};
}

class TsslWorkerGate final {
public:
    TsslWorkerGate() : m_oldMaximum(QThreadPool::globalInstance()->maxThreadCount())
    {
        QThreadPool::globalInstance()->setMaxThreadCount(1);
        m_worker = QtConcurrent::run([this] { m_entered.release(); m_release.acquire(); });
        m_entered.acquire();
    }
    ~TsslWorkerGate()
    {
        release();
        m_worker.waitForFinished();
        QThreadPool::globalInstance()->waitForDone();
        QThreadPool::globalInstance()->setMaxThreadCount(m_oldMaximum);
    }
    void release()
    {
        if (!m_released) { m_released = true; m_release.release(); }
    }
private:
    int m_oldMaximum;
    QSemaphore m_entered;
    QSemaphore m_release;
    QFuture<void> m_worker;
    bool m_released {false};
};

ServiceCard card(const QString& id, bool privateMode = false)
{
    return {.server = {.id = id, .name = id, .baseUrl = "https://localhost/", .username = "tester",
                      .serviceType = ServiceType::WebDAV, .trustSelfSignedCertificate = true,
                      .autoLogin = false, .privateMode = privateMode}};
}
class DirectoryEndpoint final : public QTcpServer {
public:
    int lists {0};
    int uploads {0};
    bool allowUploads {false};
    QByteArray audio;
    DirectoryEndpoint()
    {
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (auto* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                    auto bytes = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", bytes);
                    const auto end = bytes.indexOf("\r\n\r\n");
                    if (end < 0 || socket->property("handled").toBool()) return;
                    qint64 length = 0;
                    for (const auto& line : bytes.first(end).split('\n'))
                        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toLongLong();
                    if (bytes.size() < end + 4 + length) return;
                    socket->setProperty("handled", true);
                    if (bytes.startsWith("PROPFIND")) {
                        ++lists;
                        const QByteArray body = audio.isEmpty() ? QByteArray("<d:multistatus xmlns:d=\"DAV:\"/>")
                            : QByteArray(R"(<d:multistatus xmlns:d="DAV:"><d:response><d:href>/track.flac</d:href>
                                <d:propstat><d:prop><d:resourcetype/><d:getcontenttype>audio/flac</d:getcontenttype>
                                </d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response></d:multistatus>)");
                        socket->write("HTTP/1.1 207 Multi-Status\r\nContent-Length: " + QByteArray::number(body.size()) +
                                      "\r\nConnection: close\r\n\r\n" + body);
                        socket->disconnectFromHost();
                    } else if (bytes.startsWith("GET /track.flac ")) {
                        socket->write("HTTP/1.1 200 OK\r\nContent-Type: audio/flac\r\nContent-Length: "
                                      + QByteArray::number(audio.size()) + "\r\nConnection: close\r\n\r\n" + audio);
                        socket->disconnectFromHost();
                    } else if (bytes.startsWith("PUT")) {
                        auto* timer = new QTimer(socket);
                        connect(timer, &QTimer::timeout, socket, [this, socket, timer]() {
                            if (!allowUploads) return;
                            timer->stop();
                            ++uploads;
                            socket->write("HTTP/1.1 201 Created\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                            socket->disconnectFromHost();
                        });
                        timer->start(5);
                    }
                });
            }
        });
    }
};

// PlaybackInfo replies are released explicitly so navigation and later playback
// requests can overtake them without relying on network timing.
class PlaybackInfoEndpoint final : public QTcpServer {
public:
    struct DetailRequest {
        QPointer<QTcpSocket> socket;
        QString id;
        bool singleItem;
    };
    QList<QPointer<QTcpSocket>> pending;
    QList<QJsonObject> reports;
    bool holdDetails {false};
    QList<DetailRequest> details;
    QSslCertificate certificate;
    QSslKey privateKey;
    QList<QByteArray> streamRequests;
    QHash<QString, QByteArray> detailResponses;

    PlaybackInfoEndpoint()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                    const auto bytes = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", bytes);
                    const auto end = bytes.indexOf("\r\n\r\n");
                    if (end < 0 || socket->property("handled").toBool()) return;
                    qint64 length = 0;
                    for (const auto& line : bytes.first(end).split('\n'))
                        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toLongLong();
                    if (bytes.size() < end + 4 + length) return;
                    socket->setProperty("handled", true);
                    const QUrl url(QString::fromUtf8(bytes.split(' ').value(1)));
                    if (!detailResponses.isEmpty()) {
                        const auto key = QString::fromLatin1(bytes.split(' ').first()) + " " + url.path();
                        if (detailResponses.contains(key)) {
                            const auto body = detailResponses.value(key);
                            reply(socket, body, body == "error");
                            return;
                        }
                    }
                    if (url.path().endsWith("/PlaybackInfo")) {
                        pending.append(socket);
                        return;
                    }
                    if (url.path().startsWith("/Videos/")) {
                        streamRequests.append(bytes);
                        socket->write("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes 0-4/5\r\n"
                                      "Content-Length: 5\r\nConnection: close\r\n\r\nmedia");
                        socket->disconnectFromHost();
                        return;
                    }
                    if (url.path().startsWith("/Sessions/Playing")) {
                        reports.append(QJsonDocument::fromJson(bytes.mid(end + 4, length)).object());
                    }
                    if (url.path().endsWith("/Views") || url.path() == "/UserViews") {
                        reply(socket, R"({"Items":[{"Id":"library","Name":"Library","CollectionType":"movies"}],"TotalRecordCount":1})");
                        return;
                    }
                    auto id = QUrlQuery(url).queryItemValue("Ids");
                    const bool singleItem = url.path().startsWith("/Items/movie-");
                    if (singleItem) id = url.path().section('/', -1);
                    if (holdDetails && !id.isEmpty()) {
                        details.append({socket, id, singleItem});
                        return;
                    }
                    const QJsonObject item {{"Id", id}, {"Name", id}, {"Type", "Movie"}};
                    const auto body = singleItem ? item : QJsonObject {
                        {"Items", id.isEmpty() ? QJsonArray() : QJsonArray {item}}, {"TotalRecordCount", id.isEmpty() ? 0 : 1}};
                    reply(socket, QJsonDocument(body).toJson(QJsonDocument::Compact));
                });
            }
        });
    }

    void release(int index, bool fail = false)
    {
        const QJsonObject source {{"Id", QString("source-%1").arg(index)}};
        const QJsonObject body {{"PlaySessionId", QString("session-%1").arg(index)},
            {"MediaSources", QJsonArray {source}}};
        reply(pending.at(index), QJsonDocument(body).toJson(QJsonDocument::Compact), fail);
    }

    void releaseDetails(int index, bool fail = false, const QJsonObject& userData = {})
    {
        const auto& request = details.at(index);
        QJsonObject item {{"Id", request.id}, {"Name", request.id}, {"Type", "Movie"}};
        if (!userData.isEmpty()) item.insert("UserData", userData);
        const auto body = request.singleItem ? item : QJsonObject {{"Items", QJsonArray {item}}, {"TotalRecordCount", 1}};
        reply(request.socket, QJsonDocument(body).toJson(QJsonDocument::Compact), fail);
    }

    UserSession session(const QString& type) const
    {
        return {.server = {.id = "playback-test", .name = "Playback test",
                    .baseUrl = certificate.isNull() ? QString("http://127.0.0.1:%1").arg(serverPort())
                                                    : QString("https://localhost:%1").arg(serverPort()),
                    .username = "tester",
                    .serviceType = type == "Emby" ? ServiceType::Emby : ServiceType::Jellyfin, .autoLogin = true},
            .userId = "user", .username = "tester", .accessToken = "test-token", .createdAt = QDateTime::currentDateTimeUtc()};
    }

protected:
    void incomingConnection(qintptr descriptor) override
    {
        if (certificate.isNull()) {
            QTcpServer::incomingConnection(descriptor);
            return;
        }
        auto* socket = new QSslSocket(this);
        if (!socket->setSocketDescriptor(descriptor)) {
            socket->deleteLater();
            return;
        }
        socket->setLocalCertificate(certificate);
        socket->setPrivateKey(privateKey);
        socket->setPeerVerifyMode(QSslSocket::VerifyNone);
        addPendingConnection(socket);
        socket->startServerEncryption();
    }

private:
    static void reply(QTcpSocket* socket, const QByteArray& body, bool fail = false)
    {
        if (!socket) return;
        socket->write(QByteArray(fail ? "HTTP/1.1 400 Bad Request" : "HTTP/1.1 200 OK")
            + "\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size())
            + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
    }
};
}

class AppViewModelStateTest final : public QObject {
    Q_OBJECT
    QTemporaryDir m_settingsDirectory;
    QSettings::Format m_originalFormat {QSettings::defaultFormat()};
private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QVERIFY2(LocalTlsTest::configureBackend(),
                 "macOS TLS fixtures require Qt's OpenSSL backend and OpenSSL 3 runtime libraries");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
        qmlRegisterType<MpvVideoItem>("VibePlayer", 1, 0, "MpvVideoItem");
        QQuickStyle::setStyle("Fusion");
    }
    void cleanupTestCase() { QSettings::setDefaultFormat(m_originalFormat); }
#ifdef Q_OS_WIN
    void windowsTrayMenu()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        AppViewModel vm(nullptr, temporary.filePath("session.db"));
        vm.setAutomaticUpdateCheck(false);
        vm.setLanguageMode("zh_CN");
        vm.setThemeMode("light");
        TrayController tray;
        tray.setMinimizeToTray(false);
        tray.setIcon(QIcon(":/app/icons/vesper/vesper.png"));
        QQuickWindow window;
        tray.attachWindow(&window);
        tray.attachWindowsMenu(vm);
        auto* icon = tray.findChild<QSystemTrayIcon*>();
        QVERIFY(icon);
        auto* menu = icon->contextMenu();
        QVERIFY(menu);
        const auto actions = menu->actions();
        QCOMPARE(actions.size(), 3);
        QCOMPARE(actions.first()->text(), QString("显示 Vesper"));
        QVERIFY(actions[1]->isSeparator());
        QCOMPARE(actions.last()->text(), QString("退出 Vesper"));
        QVERIFY(!actions.first()->icon().isNull());
        QVERIFY(!actions.last()->icon().isNull());
        menu->popup(QPoint(30, 30));
        menu->setActiveAction(actions.first());
        QVERIFY(menu->actionGeometry(actions.first()).height() >= 32);
        QCOMPARE(menu->actionGeometry(actions.first()).height(), menu->actionGeometry(actions.last()).height());
        const auto light = menu->palette().color(QPalette::Window);
        QTest::keyClick(menu, Qt::Key_Down);
        QCOMPARE(menu->activeAction(), actions.last());
        QTest::keyClick(menu, Qt::Key_Escape);
        QVERIFY(!menu->isVisible());
        QVERIFY(!window.isVisible());

        vm.setLanguageMode("en_US");
        vm.setThemeMode("dark");
        QCOMPARE(actions.first()->text(), QString("Show Vesper"));
        QCOMPARE(actions.last()->text(), QString("Quit Vesper"));
        menu->popup(QPoint(30, 30));
        QVERIFY(menu->palette().color(QPalette::Window).lightness() < light.lightness());
        window.setWindowState(Qt::WindowMinimized);
        menu->setActiveAction(actions.first());
        QTest::keyClick(menu, Qt::Key_Return);
        QVERIFY(!menu->isVisible());
        QVERIFY(window.isVisible());
        QVERIFY(!window.windowStates().testFlag(Qt::WindowMinimized));
    }
    void windowsTrayPlayback()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        const auto restoreSettings = qScopeGuard([this] {
            QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
        });
        AppViewModel vm(nullptr, temporary.filePath("session.db"));
        vm.setAutomaticUpdateCheck(false);
        vm.initialize();
        vm.setLanguageMode("zh_CN");
        vm.setThemeMode("light");
        TrayController tray;
        tray.setMinimizeToTray(false);
        tray.setIcon(QIcon(":/app/icons/vesper/vesper.png"));
        tray.attachWindowsMenu(vm);
        MpvVideoItem player;
        tray.attachPlayback(vm, player);
        auto* menu = tray.findChild<QSystemTrayIcon*>()->contextMenu();
        auto* header = menu->findChild<QAction*>("trayNowPlaying");
        auto* title = menu->findChild<QLabel*>("trayTitle");
        auto* status = menu->findChild<QLabel*>("trayStatus");
        QVERIFY(header && title && status);
        QVERIFY(!header->isVisible());
        vm.setLinkPlaybackAddress("https://example.invalid/Day%20%26%20Night.mp4?token=private");
        QVERIFY(vm.playLink());
        // With no video surface, playback is deferred until we signal the first frame.
        player.setSource(vm.currentPlaybackUrl());
        QVERIFY(!header->isVisible());
        player.playbackRestarted();
        QVERIFY(header->isVisible() && !header->isEnabled());
        menu->popup(QPoint(30, 30));
        QVERIFY(title->isVisible());
        QCOMPARE(title->text(), QString("Day & Night.mp4"));
        QVERIFY(status->text().contains("正在播放"));
        const auto width = menu->width();
        vm.setLinkPlaybackAddress("https://example.invalid/" + QString(120, 'A') + ".mp4");
        QVERIFY(vm.playLink());
        player.setSource(vm.currentPlaybackUrl());
        QVERIFY(!header->isVisible() && title->text().isEmpty());
        player.playbackRestarted();
        QTRY_VERIFY(title->isVisible());
        QVERIFY(title->text().size() < 120);
        QCOMPARE(menu->width(), width);
        QVERIFY(menu->actionGeometry(header).contains(title->mapTo(menu, title->rect().center())));
        vm.setLanguageMode("en_US");
        QVERIFY(status->text().contains("Now Playing"));
        QVERIFY(vm.changePrivacyPin({}, "1234", "1234"));
        QVERIFY(vm.unlockPrivacyMode("1234"));
        QCOMPARE(title->text(), QString("Vesper"));
        player.playbackEnded(10, true, false);
        QVERIFY(!header->isVisible() && title->text().isEmpty());
        player.playbackRestarted();
        player.playbackEnded(0, false, true);
        QVERIFY(!header->isVisible());
        player.playbackRestarted();
        player.stop();
        QVERIFY(!header->isVisible());
        menu->hide();
    }
#endif
#ifdef Q_OS_MACOS
    void macAutoLoginCacheIsolation()
    {
        ServiceCredentialCache cache;
        auto server = card("cache-test").server;
        server.autoLogin = true;
        cache.remember(server, "fixture");
        QVERIFY(cache.lookup(server).value == "fixture");
        auto changed = server;
        changed.username = "other";
        QVERIFY(cache.lookup(changed).value.isEmpty());
        changed = server;
        changed.baseUrl = "https://other.invalid/";
        QVERIFY(cache.lookup(changed).value.isEmpty());
        changed = server;
        changed.serviceType = ServiceType::Navidrome;
        QVERIFY(cache.lookup(changed).value.isEmpty());
        changed = server;
        changed.privateMode = true;
        QVERIFY(cache.lookup(changed).value.isEmpty());
        changed = server;
        changed.autoLogin = false;
        QVERIFY(cache.lookup(changed).value.isEmpty());
        cache.forget(server.id);
        cache.remember(changed, "disabled");
        QVERIFY(cache.lookup(server).value.isEmpty());
    }

    void macWebDavAutoLoginReentry()
    {
        TsslViewModelProfile profile;
        QTemporaryDir temporary;
        DirectoryEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost));
        AppViewModel vm(nullptr, temporary.filePath("dav.db"));
        vm.initialize();
        vm.setPageTransitionsEnabled(false);
        vm.beginAddServiceCard();
        vm.setServiceType("WebDAV");
        vm.setServerUrl(QString("http://127.0.0.1:%1/").arg(endpoint.serverPort()));
        vm.setUsername(QUuid::createUuid().toString(QUuid::WithoutBraces));
        vm.setAutoLogin(true);
        vm.saveServiceCard();
        QTRY_COMPARE(vm.services()->count(), 1);
        const auto serviceId = vm.services()->cardAt(0)->server.id;
        const auto cleanup = qScopeGuard([&] { static_cast<void>(CredentialStore::deletePassword(serviceId)); });
        QVERIFY(CredentialStore::savePassword(serviceId, vm.username(), "fixture"));
        QSignalSpy prompts(&vm, &AppViewModel::passwordRequired);
        vm.selectServiceCard(0);
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        vm.backToServices();
        QVERIFY(CredentialStore::deletePassword(serviceId));
        vm.selectServiceCard(0);
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        QCOMPARE(endpoint.lists, 2);
        QCOMPARE(prompts.size(), 0);
        vm.logout();
        vm.selectServiceCard(0);
        QTRY_COMPARE(prompts.size(), 1);
        vm.loginSelectedService("replacement");
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        vm.backToServices();
        vm.editServiceCard(0);
        vm.setPassword("updated");
        vm.saveServiceCard();
        QVERIFY(!vm.hasError());
        QVERIFY(CredentialStore::deletePassword(serviceId));
        vm.selectServiceCard(0);
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        vm.backToServices();
        const auto service = *vm.services()->cardAt(0);
        vm.deleteServiceCard(0, false);
        QTRY_COMPARE(vm.services()->count(), 0);
        vm.services()->setCards({service});
        vm.selectServiceCard(0);
        QTRY_COMPARE(prompts.size(), 2);
        vm.editServiceCard(0);
        vm.setAutoLogin(false);
        vm.saveServiceCard();
        QTRY_VERIFY(!vm.services()->cardAt(0)->server.autoLogin);
        vm.selectServiceCard(0);
        QTRY_COMPARE(prompts.size(), 3);
    }

    void macTrayMenu()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        AppViewModel vm(nullptr, temporary.filePath("session.db"));
        vm.setAutomaticUpdateCheck(false);
        vm.setLanguageMode("zh_CN");
        TrayController tray;
        QQuickWindow window;
        tray.attachWindow(&window);
        tray.attachMacMenu(vm, nullptr);
        tray.setIcon(QIcon(":/app/icons/vesper/vesper.png"));
        auto* icon = tray.findChild<QSystemTrayIcon*>();
        QVERIFY(icon && icon->icon().isMask());
        QVERIFY(!icon->icon().pixmap(36, 36).isNull());
        auto* menu = icon->contextMenu();
        QVERIFY(menu);
        QVERIFY(macTrayAction(menu, "显示 Vesper"));
        QVERIFY(macTrayAction(menu, "退出 Vesper"));
        QVERIFY(macTrayAction(menu, "设置…"));
        QVERIFY(!macTrayAction(menu, "暂停"));
        if (QT_VERSION >= QT_VERSION_CHECK(6, 7, 0) && QGuiApplication::platformName() == "cocoa") {
            for (auto* item : menu->actions()) {
                if (!item->isSeparator()) QVERIFY2(!item->icon().isNull(), qPrintable(item->text()));
            }
            QCOMPARE(macVisibleMenuItems(menu), QStringList({"显示 Vesper", "-", "本地播放", "链接播放",
                                                           "-", "设置…", "退出 Vesper"}));
        }
        vm.setLanguageMode("en_US");
        QVERIFY(macTrayAction(menu, "Show Vesper"));
        QVERIFY(macTrayAction(menu, "Quit Vesper"));
        auto* local = macTrayAction(menu, "Local Playback");
        QVERIFY(local);
        local->trigger();
        QVERIFY(window.isVisible());
        QCOMPARE(vm.currentView(), QString("local"));
        auto* link = macTrayAction(menu, "Link Playback");
        QVERIFY(link);
        link->trigger();
        QCOMPARE(vm.currentView(), QString("link"));
        vm.openLocalPlaybackForVerification(QUrl::fromLocalFile(temporary.filePath("demo.mp4")));
        QVERIFY(!macTrayAction(menu, "Settings…"));
        local->trigger();
        QCOMPARE(vm.currentView(), QString("player"));
    }
    void macVideoMediaControls()
    {
        if (QGuiApplication::platformName() != "cocoa") QSKIP("Requires a native Cocoa video host");
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("Requires FFmpeg for the video fixture");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QFile video(temporary.filePath("test.mp4"));
        QCOMPARE(QProcess::execute(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "color=size=320x180:rate=10:d=30",
            "-f", "lavfi", "-i", "anullsrc=d=30", "-map", "0:v", "-map", "1:a", "-map", "1:a",
            "-c:v", "mpeg4", "-c:a", "aac", "-movflags", "+faststart", video.fileName()}), 0);
        QVERIFY(video.open(QIODevice::ReadOnly));
        const auto body = video.readAll();
        QFile subtitle(temporary.filePath("external.srt"));
        QVERIFY(subtitle.open(QIODevice::WriteOnly));
        subtitle.write("1\n00:00:00,000 --> 00:00:28,000\nVesper\n");
        subtitle.close();
        QTcpServer origin;
        QVERIFY(origin.listen(QHostAddress::LocalHost));
        connect(&origin, &QTcpServer::newConnection, &origin, [&] {
            auto* socket = origin.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->peek(65536).contains("\r\n\r\n")) return;
                socket->readAll();
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
        const QUrl direct(QString("http://127.0.0.1:%1/test.mp4").arg(origin.serverPort()));
        WebDavPlaybackProxy proxy;
        ServerConfig server;
        server.serviceType = ServiceType::WebDAV;
        server.baseUrl = direct.adjusted(QUrl::RemoveFilename).toString();
        const auto proxied = proxy.streamUrlFor(server, {}, direct);
        QVERIFY(!proxied.isEmpty() && proxied != direct);
        AppViewModel vm(nullptr, temporary.filePath("session.db"));
        vm.setAutomaticUpdateCheck(false);
        QQuickWindow window;
        window.resize(320, 180);
        MpvVideoItem player(window.contentItem());
        player.setSize(window.size());
        attachMacMediaControls(player, vm);
        TrayController tray;
        tray.attachWindow(&window);
        tray.attachMacMenu(vm, &player);
        auto* menu = tray.findChild<QSystemTrayIcon*>()->contextMenu();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        for (const auto& url : {QUrl::fromLocalFile(video.fileName()), direct, proxied}) {
            vm.openLocalPlaybackForVerification(url);
            player.setSource(url);
            QTRY_VERIFY(player.position() > 0.1);
            QTRY_VERIFY(macNowPlayingSnapshot().value("video").toBool());
            QVERIFY(macNowPlayingSnapshot().value("skip").toBool());
            QVERIFY(!macNowPlayingSnapshot().value("asset").toBool());
            if (url.isLocalFile()) {
                QTRY_COMPARE(player.audioTracks()->count(), 2);
                player.selectAudioTrack(1);
                QTRY_VERIFY(player.audioTracks()->trackAt(1) && player.audioTracks()->trackAt(1)->selected);
                player.loadExternalSubtitle(QUrl::fromLocalFile(subtitle.fileName()));
                QTRY_COMPARE(player.subtitleTracks()->count(), 1);
                QVERIFY(macTrayAction(menu, "Local Playback Verification"));
                QVERIFY(!macTrayAction(menu, vm.trText("local.title")));
                auto* pause = macTrayAction(menu, vm.trText("action.pause"));
                QVERIFY(pause);
                pause->trigger();
                QTRY_VERIFY(macNowPlayingSnapshot().value("paused").toBool());
                QVERIFY(macTrayAction(menu, vm.trText("action.play")));
                handleMacMediaCommand(player, vm, MacMediaCommand::Seek, 12);
                QTRY_VERIFY(qAbs(macNowPlayingSnapshot().value("position").toDouble() - 12) < 0.5);
                auto* forward = macTrayAction(menu, vm.trText("tray.forward"));
                QVERIFY(forward);
                forward->trigger();
                QTRY_VERIFY(qAbs(player.position() - 27) < 0.5);
                handleMacMediaCommand(player, vm, MacMediaCommand::SkipBackward);
                QTRY_VERIFY(qAbs(player.position() - 12) < 0.5);
                handleMacMediaCommand(player, vm, MacMediaCommand::Play);
                QTRY_VERIFY(player.position() > 12.1);
                player.setLiveStream(true);
                QVERIFY(!macTrayAction(menu, vm.trText("tray.forward")));
                QVERIFY(!macNowPlayingSnapshot().value("canSeek").toBool());
                QVERIFY(!macNowPlayingSnapshot().value("skip").toBool());
                player.setLiveStream(false);
                QVERIFY(macNowPlayingSnapshot().value("canSeek").toBool());
                QVERIFY(vm.changePrivacyPin({}, "1234", "1234"));
                QVERIFY(vm.unlockPrivacyMode("1234"));
                QCOMPARE(macNowPlayingSnapshot().value("title").toString(), QString("Vesper"));
                QVERIFY(!macTrayAction(menu, "Local Playback Verification"));
                QVERIFY(macTrayAction(menu, "Vesper"));
                vm.exitPrivacyMode();
            }
            player.setSource({});
            QVERIFY(macNowPlayingSnapshot().isEmpty());
            QVERIFY(!macTrayAction(menu, vm.trText("action.pause")));
        }
    }

    void macUnifiedTitleBar()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        AppViewModel vm(nullptr, temporary.filePath("session.db"));
        vm.setAutomaticUpdateCheck(false);
        suppressStartupFfmpegWarning(vm);
        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        const auto item = [window](const QString& name) {
            return QQmlExpression(qmlContext(window), window, name).evaluate().value<QQuickItem*>();
        };
        auto* header = item("windowHeader");
        auto* title = item("pageTitleRow");
        auto* actions = item("serviceActionGroup");
        auto* page = item("mainPageRoot");
        QVERIFY(header && title && actions && page);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        if (QGuiApplication::platformName() == "cocoa") {
            QTRY_VERIFY(appearance.titleBarLeftInset() > 0);
        }
        QCOMPARE(header->mapToScene({}).y(), 0);
        QVERIFY(header->height() >= 52 && header->height() <= 56);
        QCOMPARE(page->mapToScene({}).y(), header->height());
        const auto center = [](QQuickItem* target) {
            return target->mapToScene(target->boundingRect().center());
        };
        QVERIFY(title->mapToScene({}).x() >= appearance.titleBarLeftInset());
        QVERIFY(qAbs(center(title).y() - center(header).y()) <= 1);
        QCOMPARE(center(actions), center(header));
        const QPoint offset(24, 0);
        for (const auto& start : {QPoint(window->width() - 100, 10), center(title).toPoint()}) {
            const auto position = window->position();
            QTest::mousePress(window, Qt::LeftButton, {}, start);
            QTest::mouseMove(window, start + offset);
            QTest::mouseRelease(window, Qt::LeftButton, {}, start);
            QTRY_COMPARE(window->position(), position + offset);
        }
        auto* more = item("serviceMoreButton");
        QVERIFY(more);
        if (QGuiApplication::platformName() == "cocoa") {
            const bool hadToolbar = hasMacUnifiedToolbar(window);
            window->showFullScreen();
            QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
            QTRY_COMPARE(appearance.titleBarLeftInset(), 0);
            QTRY_VERIFY(!hasMacUnifiedToolbar(window));
            QVERIFY(title->isVisible() && actions->isVisible() && more->isEnabled());
            QCOMPARE(center(actions), center(header));
            QCOMPARE(page->mapToScene({}).y(), header->height());
            QTest::mouseClick(window, Qt::LeftButton, {}, center(more).toPoint());
            QTRY_VERIFY(more->property("selected").toBool());
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!more->property("selected").toBool());
            window->showNormal();
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
            QTRY_VERIFY(appearance.titleBarLeftInset() > 0);
            QCOMPARE(hasMacUnifiedToolbar(window), hadToolbar);
            QVERIFY(title->mapToScene({}).x() >= appearance.titleBarLeftInset());
        }
        const auto position = window->position();
        QTest::mouseClick(window, Qt::LeftButton, {}, center(more).toPoint());
        QTRY_VERIFY(more->property("selected").toBool());
        QCOMPARE(window->position(), position);
    }
#endif
    void historyOverviewAndRetention()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("history.db");
        SessionRepository repository("history-overview-test", path);
        QVERIFY(repository.initialize());
        const auto previousDays = repository.historyRetentionDays();
        const auto resetDays = qScopeGuard([&] { repository.setHistoryRetentionDays(previousDays); });
        repository.setHistoryRetentionDays(30);
        for (int i = 0; i < 12; ++i) {
            const auto date = QDate::currentDate().addDays(i < 10 ? -i / 3 : -9);
            const auto time = QDateTime(date, QTime(21 - i, 15)).toUTC();
            const auto url = QString("https://example.org/media/%1.mkv").arg(i);
            QVERIFY(repository.savePlaybackHistory({
                .id = QString::number(i),
                .source = i < 10 ? PlaybackHistorySource::Link : PlaybackHistorySource::Local,
                .replayTarget = i < 10 ? url : temporary.filePath(QString::number(i) + ".mp4"),
                .title = QString("Coastlines · Episode %1").arg(i + 1),
                .playedDate = date, .playedAt = time, .updatedAt = time,
                .positionSeconds = i % 2 == 0 ? 600 : 1200, .durationSeconds = 1200,
                .completed = i % 2 != 0, .privacyMode = i == 11,
            }));
        }
        AppViewModel vm(nullptr, path);
        vm.setAutomaticUpdateCheck(false);
        suppressStartupFfmpegWarning(vm);
        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        auto* page = window->findChild<QQuickItem*>("globalHistoryPage");
        auto* overview = window->findChild<QQuickItem*>("playbackOverview");
        QVERIFY(page && overview);
        const auto transitions = vm.pageTransitionsEnabled();
        const auto restoreTransitions = qScopeGuard([&] { vm.setPageTransitionsEnabled(transitions); });
        vm.setPageTransitionsEnabled(true);
        QSignalSpy entrance(overview, SIGNAL(phaseChanged()));
        QSignalSpy slide(page, SIGNAL(filterRevealChanged()));
        vm.openGlobalHistory();
        vm.refreshGlobalHistory();
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 11);
        QCOMPARE(vm.globalPlaybackHistory()->count(), 10);
        QVERIFY(vm.globalHistoryHasMore());
        QCOMPARE(vm.globalHistorySummary().value("activeDays").toInt(), 5);
        QCOMPARE(vm.globalHistorySummary().value("inProgress").toInt(), 6);
        QCOMPARE(vm.globalHistorySummary().value("completed").toInt(), 5);
        const auto week = vm.globalHistorySummary().value("week").toList();
        QCOMPARE(week.size(), 7);
        QCOMPARE(week.last().toMap().value("value").toInt(), 3);
        vm.loadMoreGlobalHistory();
        QTRY_COMPARE(vm.globalPlaybackHistory()->count(), 11);
        QVERIFY(!vm.globalHistoryHasMore());
        QTRY_VERIFY(overview->property("animate").toBool());
        QTRY_COMPARE(overview->property("phase").toReal(), 1.0);
        QVERIFY(!entrance.isEmpty());
        vm.setGlobalHistoryFilter("Local");
        QVERIFY(page->property("switching").toBool());
        QCOMPARE(vm.globalPlaybackHistory()->count(), 11);
        QCOMPARE(vm.globalHistorySummary().value("total").toInt(), 11);
        vm.setGlobalHistoryFilter("Link");
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 10);
        QVERIFY(!page->property("switching").toBool());
        QTRY_COMPARE(page->property("filterReveal").toReal(), 1.0);
        QVERIFY(!slide.isEmpty());
        QVERIFY(!vm.globalHistoryHasMore());
        slide.clear();
        vm.setPageTransitionsEnabled(false);
        vm.setGlobalHistoryFilter("IPTV");
        QTRY_VERIFY(!vm.globalHistoryLoading());
        QCOMPARE(vm.globalPlaybackHistory()->count(), 0);
        QCOMPARE(page->property("filterReveal").toReal(), 1.0);
        QVERIFY(!overview->property("animate").toBool());
        vm.setGlobalHistoryFilter("All");
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 11);
        QVERIFY(slide.isEmpty());
        QVERIFY(vm.setHistoryFilters(1, 1, {}, {}));
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 2);
        QCOMPARE(vm.globalPlaybackHistory()->count(), 2);
        QVERIFY(!vm.globalHistoryHasMore());
        const auto day = QDate::currentDate().addDays(-1).toString(Qt::ISODate);
        QVERIFY(!vm.setHistoryFilters(2, -1, "2025-02-30", day));
        QVERIFY(!vm.setHistoryFilters(2, -1, QDate::currentDate().toString(Qt::ISODate), day));
        QVERIFY(vm.setHistoryFilters(2, -1, day, day));
        QTRY_VERIFY(!vm.globalHistoryLoading());
        QCOMPARE(vm.globalHistorySummary().value("completed").toInt(), 2);
        QCOMPARE(vm.globalPlaybackHistory()->count(), 2);
        vm.resetHistoryFilters();
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 11);
        vm.setPageTransitionsEnabled(true);
        vm.openGlobalHistoryManagement();
        QCOMPARE(vm.globalHistoryDates().size(), 5);
        const auto evaluate = [window](const QString& script) {
            return QQmlExpression(qmlContext(window), window, script).evaluate();
        };
        evaluate("historyRangeDialog.open()");
        QTRY_VERIFY(evaluate("historyRangeDialog.opened").toBool());
        evaluate("rangeStart.text = 'invalid'; historyRangeDialog.applyRange()");
        QVERIFY(evaluate("historyRangeDialog.invalid").toBool());
        QCOMPARE(vm.historyRange(), 0);
        evaluate("rangeStart.text = rangeEnd.text; historyRangeDialog.applyRange()");
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 3);
        QCOMPARE(vm.historyRange(), -1);
        vm.resetHistoryFilters();
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 11);
        evaluate("historyRetentionDialog.open()");
        QTRY_VERIFY(evaluate("historyRetentionDialog.opened").toBool());
        evaluate("historyDaysInput.text = '3651'");
        QVERIFY(!evaluate("historyDaysSave.enabled").toBool());
        evaluate("historyDaysInput.text = '5'");
        QVERIFY(evaluate("historyDaysSave.enabled").toBool());
        QVERIFY(evaluate("historyRetentionDialog.shortening").toBool());
        evaluate("historyRetentionDialog.reject()");
        QCOMPARE(vm.historyRetentionDays(), 30);
        QTRY_VERIFY(!evaluate("historyRetentionDialog.visible").toBool());
        evaluate("historyRetentionDialog.open()");
        QTRY_VERIFY(evaluate("historyRetentionDialog.opened").toBool());
        QCOMPARE(evaluate("historyDaysInput.text").toString(), QString("30"));
        evaluate("historyDaysInput.text = '5'");
        evaluate("historyRetentionDialog.accept()");
        QCOMPARE(repository.historyRetentionDays(), 5);
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 10);
        QCOMPARE(vm.globalHistoryDates().size(), 4);
        QVERIFY(!vm.globalHistorySummary().value("week").toList().first().toMap().value("retained").toBool());
        vm.setHistoryRetentionDays(30);
        const auto remaining = repository.loadPlaybackHistory(true, 0, 20);
        QVERIFY(remaining);
        QCOMPARE(remaining->size(), size_t {10});
        QVERIFY(repository.addDailyUsage(card("one").server, false, 3600, 20480, 1024, 0, 0));
        QVERIFY(repository.addDailyUsage(card("two").server, false, 900, 10240, 1024, 0, 0));
        // A public server can also have private viewing sessions.
        QVERIFY(repository.saveServer(card("one").server));
        QVERIFY(repository.addDailyUsage(card("one").server, true, 300, 10240, 1024, 0, 0));
        vm.openHistoryStats();
        QTRY_COMPARE(vm.historyWatchSummary().value("activeDays").toInt(), 1);
        QCOMPARE(vm.historyWatchSummary().value("tracked").toLongLong(), 4500);
        QCOMPARE(vm.historyWatchSummary().value("hours").toList().size(), 24);
        QCOMPARE(vm.historyWatchSummary().value("current").toMap().value("watch").toLongLong(), 4500);
        QCOMPARE(vm.historyWatchSummary().value("sources").toList().size(), 1);
        QVERIFY(!vm.historyWatchSummary().value("heat").toList().isEmpty());
        QCOMPARE(vm.historyWatchSummary().value("average").toLongLong(), 4500);
        QCOMPARE(vm.historyWatchSummary().value("week").toList().last().toMap().value("value").toLongLong(), 4500);
        auto local = card("local-watch").server;
        local.serviceType = ServiceType::Local;
        QVERIFY(repository.addDailyUsage(local, false, 1500, 0, 0, 0, 0));
        vm.refreshHistoryStats();
        QTRY_COMPARE(vm.historyTotalWatchSeconds(), 6000);
        const auto sources = vm.historyWatchSummary().value("sources").toList();
        QCOMPARE(sources.size(), 2);
        QCOMPARE(sources.last().toMap().value("type").toString(), QString("Local"));
        QCOMPARE(sources.last().toMap().value("ratio").toDouble(), 0.25);
        const auto heat = vm.historyWatchSummary().value("heat").toList();
        const auto today = QDate::currentDate();
        QCOMPARE(heat.size(), 365);
        const auto cell = heat.last().toMap();
        QCOMPARE(cell.value("level").toInt(), 3);
        const auto summary = vm.historyWatchSummary();
        QCOMPARE(summary.value("windows").toMap().value("30").toMap().value("active").toInt(), 1);
        QCOMPARE(summary.value("review").toMap().value("watch").toLongLong(), 6000);
        QCOMPARE(heat.at(334).toMap().value("level").toInt(), -1);
        QCOMPARE(heat.at(335).toMap().value("level").toInt(), 0);
        QCOMPARE(cell.value("date").toString(), today.toString(Qt::ISODate));
        QCOMPARE(cell.value("seconds").toLongLong(), 6000);
        auto* calendar = window->findChild<QQuickItem*>("viewingCalendar");
        auto* grid = window->findChild<QQuickItem*>("watchYearGrid");
        QVERIFY(calendar && grid);
        QTRY_VERIFY(calendar->isVisible() && grid->width() > 0);
        QTRY_COMPARE(calendar->property("reveal").toDouble(), 1.0);
        const auto pitch = calendar->property("pitch").toReal();
        QVERIFY(pitch > 1 && pitch <= 26);
        QVERIFY(std::abs(grid->height() - pitch * 7) < 1);
        auto* detail = window->findChild<QQuickItem*>("calendarDetail");
        auto* sourcesList = window->findChild<QQuickItem*>("calendarDaySources");
        auto* ranges = window->findChild<QQuickItem*>("calendarRanges");
        QVERIFY(detail && sourcesList && ranges && window->findChild<QQuickItem*>("monthlyViewingReview"));
        QCOMPARE(calendar->property("span").toInt(), 30);
        const auto offset = calendar->property("offset").toInt();
        QCOMPARE(offset, today.addDays(-29).dayOfWeek() % 7);
        QTRY_COMPARE(calendar->property("sweep").toReal(), 1.0);
        const auto point = grid->mapToScene({((offset + 29) / 7 + 0.5) * pitch, ((offset + 29) % 7 + 0.5) * pitch}).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        QTRY_COMPARE(calendar->property("selected").toInt(), 29);
        QCOMPARE(calendar->property("breakdown").toMap().value("seconds").toLongLong(), 6000);
        QTRY_COMPARE(sourcesList->property("count").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Left);
        QTRY_COMPARE(calendar->property("selected").toInt(), 22);
        QTRY_COMPARE(sourcesList->property("count").toInt(), 0);
        // A frame-synchronous hover synthesized at the stationary click point must not
        // clobber keyboard navigation back to today's cell.
        QTest::mouseMove(window, point);
        QCoreApplication::processEvents();
        QCOMPARE(calendar->property("hovered").toInt(), -1);
        QVERIFY(calendar->property("description").toString().contains(today.addDays(-7).toString(Qt::ISODate)));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(calendar->property("selected").toInt(), -1);
        QSignalSpy wave(calendar, SIGNAL(sweepChanged()));
        QVERIFY(QMetaObject::invokeMethod(ranges, "chosen", Q_ARG(QString, QStringLiteral("90"))));
        QTRY_COMPARE(calendar->property("span").toInt(), 90);
        QTRY_VERIFY(wave.count() > 1);
        QTRY_COMPARE(calendar->property("sweep").toReal(), 1.0);
        vm.setPageTransitionsEnabled(false);
        QVERIFY(QMetaObject::invokeMethod(ranges, "chosen", Q_ARG(QString, QStringLiteral("180"))));
        QCOMPARE(calendar->property("span").toInt(), 180);
        QCOMPARE(calendar->property("sweep").toReal(), 1.0);
        QVERIFY(QMetaObject::invokeMethod(ranges, "chosen", Q_ARG(QString, QStringLiteral("365"))));
        QCOMPARE(calendar->property("span").toInt(), 365);
        QCOMPARE(calendar->property("sweep").toReal(), 1.0);
        QCOMPARE(calendar->property("weeks").toInt(), 53);
        QCOMPARE(vm.historyRetentionDays(), 30);
        auto* openDay = window->findChild<QQuickItem*>("openDayPlayback");
        QVERIFY(openDay);
        QVERIFY(calendar->setProperty("selected", 0));
        QTRY_VERIFY(detail->isVisible());
        QVERIFY(!openDay->isVisible());
        QCOMPARE(calendar->property("outside").toBool(), true);
        QVERIFY(calendar->setProperty("selected", 364));
        QTRY_VERIFY(openDay->isVisible());
        QVERIFY(QMetaObject::invokeMethod(openDay, "clicked"));
        QTRY_COMPARE(vm.currentView(), QString("globalHistory"));
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 3);
        QCOMPARE(vm.globalHistoryFilter(), "All");
        QCOMPARE(vm.historyRange(), -1);
        QCOMPARE(vm.historyFrom(), today.toString(Qt::ISODate));
        QCOMPARE(vm.historyThrough(), vm.historyFrom());
    }

    void historyBatchReviewAndCleanup()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("history-batch.db");
        SessionRepository repository("history-batch-test", path);
        QVERIFY(repository.initialize());
        const auto today = QDate::currentDate();
        const auto seed = [&](int id, PlaybackHistorySource source, const QString& target,
                              bool privacy = false, const QString& service = {}) {
            const auto time = QDateTime(today, QTime(20, 59 - id)).toUTC();
            return repository.savePlaybackHistory({
                .id = QString::number(id), .source = source, .serviceId = service,
                .replayTarget = target, .title = QString("Coastlines · Episode %1").arg(id + 1),
                .playedDate = today, .playedAt = time, .updatedAt = time,
                .positionSeconds = 420, .durationSeconds = 1200, .privacyMode = privacy,
            }).has_value();
        };
        for (int i = 0; i < 10; ++i)
            QVERIFY(seed(i, PlaybackHistorySource::Link, QString("https://example.org/%1.mp4").arg(i)));
        const auto restored = temporary.filePath("restored.mp4");
        QVERIFY(seed(10, PlaybackHistorySource::Local, restored));
        QVERIFY(seed(11, PlaybackHistorySource::Local, temporary.filePath("missing.mp4")));
        QVERIFY(seed(12, PlaybackHistorySource::Local, temporary.filePath("offline/file.mp4")));
        QVERIFY(seed(13, PlaybackHistorySource::Local, temporary.filePath("private.mp4"), true));
        QVERIFY(seed(14, PlaybackHistorySource::Link, "file:///unusable"));
        QVERIFY(repository.saveServer(card("hidden").server));
        QVERIFY(repository.deleteServer("hidden", false));
        QVERIFY(seed(15, PlaybackHistorySource::WebDav, "https://localhost/video.mp4", false, "hidden"));
        QVERIFY(seed(16, PlaybackHistorySource::Iptv, "channel", false, "removed"));

        AppViewModel vm(nullptr, path);
        vm.setAutomaticUpdateCheck(false);
        suppressStartupFfmpegWarning(vm);
        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window);
        const auto click = [window](const QString& name) {
            auto* button = window->findChild<QQuickItem*>(name);
            return button && button->isEnabled() && QMetaObject::invokeMethod(button, "clicked");
        };
        const auto dialog = [window](const QString& expression) {
            return QQmlExpression(qmlContext(window), window, "historyBatchDialog." + expression).evaluate();
        };
        vm.openGlobalHistory();
        vm.refreshGlobalHistory();
        auto* rows = vm.globalPlaybackHistory();
        auto* preview = vm.historyBatchPreview();
        QTRY_COMPARE(rows->count(), 10);
        QVERIFY(click("manageHistoryBatch"));
        QVERIFY(click("selectLoadedHistory"));
        QCOMPARE(rows->selectedCount(), 10);
        vm.loadMoreGlobalHistory();
        QTRY_COMPARE(rows->count(), 16);
        QCOMPARE(rows->selectedCount(), 10);
        rows->toggleSelection(10);
        QCOMPARE(rows->selectedCount(), 11);
        QVERIFY(click("deleteSelectedHistory"));
        QTRY_VERIFY(dialog("opened").toBool());
        QCOMPARE(preview->selectedCount(), 11);
        dialog("reject()");
        QTRY_VERIFY(!dialog("visible").toBool());
        QCOMPARE(rows->selectedCount(), 11);
        QCOMPARE(preview->count(), 0);
        vm.setGlobalHistoryFilter("Local");
        QTRY_COMPARE(rows->count(), 3);
        QCOMPARE(rows->selectedCount(), 0);
        QVERIFY(click("scanInvalidHistory"));
        QTRY_VERIFY(dialog("opened").toBool());
        QCOMPARE(preview->count(), 2);
        dialog("reject()");
        QTRY_VERIFY(!dialog("visible").toBool());
        vm.setGlobalHistoryFilter("All");
        QTRY_COMPARE(rows->count(), 10);
        QVERIFY(click("scanInvalidHistory"));
        QTRY_VERIFY(dialog("opened").toBool());
        QCOMPARE(preview->count(), 4);
        QVERIFY(preview->itemById("16"));
        QVERIFY(preview->itemById("14"));
        preview->toggleSelection(3);
        QFile file(restored);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QSignalSpy finished(&vm, &AppViewModel::historyBatchFinished);
        dialog("accept()");
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.first().first().toInt(), 2);
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 14);
        QVERIFY(QFileInfo::exists(restored));
        const auto records = repository.loadPlaybackHistory(true, 0, 50);
        QVERIFY(records);
        QCOMPARE(records->size(), size_t {15});
        for (const auto& item : *records) QVERIFY(item.id != "11" && item.id != "14");

        QVERIFY(click("manageHistoryBatch"));
        rows->toggleSelection(0);
        rows->toggleSelection(1);
        QVERIFY(click("deleteSelectedHistory"));
        QTRY_VERIFY(dialog("opened").toBool());
        dialog("accept()");
        QTRY_COMPARE(finished.count(), 2);
        QCOMPARE(finished.last().first().toInt(), 2);
        QTRY_COMPARE(vm.globalHistorySummary().value("total").toInt(), 12);
        QCOMPARE(rows->selectedCount(), 0);
        vm.setGlobalHistoryFilter("Local");
        QTRY_COMPARE(rows->count(), 2);
        QVERIFY(click("manageHistoryBatch"));
        QVERIFY(click("scanInvalidHistory"));
        QTRY_VERIFY(dialog("opened").toBool());
        QCOMPARE(preview->count(), 0);
        dialog("reject()");
        QTRY_VERIFY(!dialog("visible").toBool());
        QCOMPARE(finished.count(), 2);
        QSignalSpy removed(rows, &QAbstractItemModel::rowsRemoved);
        QSignalSpy reset(rows, &QAbstractItemModel::modelReset);
        vm.deleteGlobalHistory(rows->data(rows->index(0), PlaybackHistoryListModel::RecordIdRole).toString());
        QTRY_COMPARE(rows->count(), 1);
        QCOMPARE(removed.count(), 1);
        QCOMPARE(reset.count(), 0);
    }

    void interfaceFontAppliesAndPersists()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto databasePath = temporary.filePath("session.db");
        SessionRepository settings("interface-font-test", databasePath);
        settings.setInterfaceFontFamily({});
        const auto resetFont = qScopeGuard([&] { settings.setInterfaceFontFamily({}); });
        AppViewModel vm(nullptr, databasePath);
        vm.setAutomaticUpdateCheck(false);
        suppressStartupFfmpegWarning(vm);
        QVERIFY(vm.interfaceFontFamily().isEmpty());
        QCOMPARE(vm.interfaceFont(), QFont{});
        const auto family = QStringLiteral("Inter");
        const auto families = vm.interfaceFontFamilies();
        QVERIFY(QFile::exists(QStringLiteral(":/app/fonts/Inter-Regular.ttf")));
        QCOMPARE(families.value(0), family);
        QCOMPARE(families.count(family), 1);

        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        const auto defaultFamily = window->property("font").value<QFont>().family();
        vm.openSettings();
        auto* picker = window->findChild<QObject*>("interfaceFontPicker");
        QVERIFY(picker);
        QCOMPARE(picker->property("count").toInt(), families.size() + 1);
        QCOMPARE(picker->property("currentIndex").toInt(), 0);

        const int selectedIndex = 1;
        QVERIFY(QMetaObject::invokeMethod(picker, "activated", selectedIndex));
        QCOMPARE(vm.interfaceFontFamily(), family);
        QCOMPARE(QFontInfo(vm.interfaceFont()).family(), family);
        QCOMPARE(picker->property("font").value<QFont>().family(), family);
        QCOMPARE(picker->property("currentIndex").toInt(), selectedIndex);
        QCOMPARE(window->property("font").value<QFont>().family(), family);
        QQmlExpression openDialog(qmlContext(window), window, "serviceDialog.open()");
        openDialog.evaluate();
        QVERIFY2(!openDialog.hasError(), qPrintable(openDialog.error().toString()));
        QQmlExpression dialogFont(qmlContext(window), window, "serviceDialog.font.family");
        QCOMPARE(dialogFont.evaluate().toString(), family);
        QQmlExpression closeDialog(qmlContext(window), window, "serviceDialog.close()");
        closeDialog.evaluate();
        QVERIFY2(!closeDialog.hasError(), qPrintable(closeDialog.error().toString()));
        int overlayCount = 0;
        for (auto* overlay : QGuiApplication::allWindows()) {
            if (overlay->transientParent() != window || !overlay->property("font").isValid()) {
                continue;
            }
            ++overlayCount;
            QCOMPARE(overlay->property("font").value<QFont>().family(), family);
        }
        QCOMPARE(overlayCount, 9);

        vm.setInterfaceFontFamily(QStringLiteral("Missing interface font for test"));
        QCOMPARE(vm.interfaceFontFamily(), family);
        QCOMPARE(settings.interfaceFontFamily(), family);
        {
            AppViewModel reopened(nullptr, databasePath);
            QCOMPARE(reopened.interfaceFontFamily(), family);
        }
        QVERIFY(QMetaObject::invokeMethod(picker, "activated", 0));
        QVERIFY(vm.interfaceFontFamily().isEmpty());
        QCOMPARE(window->property("font").value<QFont>().family(), defaultFamily);
        QCOMPARE(picker->property("currentIndex").toInt(), 0);
        QVERIFY(settings.interfaceFontFamily().isEmpty());
        settings.setInterfaceFontFamily(QStringLiteral("Missing interface font for test"));
        AppViewModel reopened(nullptr, databasePath);
        QVERIFY(reopened.interfaceFontFamily().isEmpty());
    }
    void staleContinueDetails_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("destination");
        QTest::addColumn<bool>("fail");
        QTest::newRow("Emby-back-success") << QString("Emby") << QString("back") << false;
        QTest::newRow("Jellyfin-recommended-pending-error") << QString("Jellyfin") << QString("recommended-pending") << true;
        QTest::newRow("Emby-search-completed-success") << QString("Emby") << QString("search-completed") << false;
        QTest::newRow("Jellyfin-continue-pending-success") << QString("Jellyfin") << QString("continue-pending") << false;
    }
    void staleContinueDetails()
    {
        QFETCH(QString, type);
        QFETCH(QString, destination);
        QFETCH(bool, fail);
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        PlaybackInfoEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        const auto path = directory.filePath("continue.db");
        SessionRepository repository("continue-seed", path);
        QVERIFY(repository.initialize());
        QVERIFY(repository.saveSession(endpoint.session(type)));
        AppViewModel vm(nullptr, path);
        vm.initialize();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0); vm.serviceCardTransitionExpanded();
        QTRY_COMPARE(vm.currentView(), QString("home"));
        QTRY_VERIFY(!vm.loading());
        endpoint.holdDetails = true;
        MediaItem item;
        item.id = "movie-a"; item.name = "Movie A"; item.itemType = "Movie";
        item.playbackPositionTicks = 120 * 10'000'000LL; item.playedPercentage = 25.0;
        vm.continueItems()->setItems({item}); vm.openContinueItem(0);
        QTRY_COMPARE(endpoint.details.size(), 1);
        QVERIFY(vm.loading());
        vm.mediaDetailsBack();
        QTRY_VERIFY(!vm.loading());
        const bool hasNewRequest = destination != "back";
        const bool pending = destination.endsWith("-pending");
        if (hasNewRequest) {
            item.id = "movie-b"; item.name = "Movie B";
            if (destination.startsWith("recommended")) {
                vm.recommendedItems()->setItems({item}); vm.openRecommendedItem(0);
            } else if (destination.startsWith("search")) {
                vm.serverSearchResults()->setItems({item}); vm.openServerSearchItem(0);
            } else if (destination.startsWith("continue")) {
                vm.continueItems()->setItems({item}); vm.openContinueItem(0);
            } else {
                vm.items()->setItems({item}); vm.openItem(0);
            }
            QTRY_COMPARE(endpoint.details.size(), 2);
            if (!pending) {
                endpoint.releaseDetails(1);
                QTRY_VERIFY(!vm.loading());
            }
        }
        const auto view = vm.currentView();
        const auto selectedId = vm.selectedItemId();
        QSignalSpy selected(&vm, &AppViewModel::selectedItemChanged);
        QSignalSpy loading(&vm, &AppViewModel::loadingChanged);
        endpoint.releaseDetails(0, fail);
        QTest::qWait(80);
        QCOMPARE(vm.currentView(), view);
        QCOMPARE(vm.selectedItemId(), selectedId);
        QCOMPARE(vm.loading(), pending);
        QCOMPARE(selected.count(), 0);
        QCOMPARE(loading.count(), 0);
        QVERIFY(!vm.hasError());
        if (pending) {
            endpoint.releaseDetails(1);
            QTRY_VERIFY(!vm.loading());
        }
        if (hasNewRequest) {
            QCOMPARE(vm.selectedItemId(), QString("movie-b"));
            vm.playSelectedItem();
            QTRY_COMPARE(endpoint.pending.size(), 1);
            endpoint.release(0);
            QTRY_COMPARE(vm.currentView(), QString("player"));
            QVERIFY(vm.currentPlaybackUrl().path().contains("movie-b"));
        }
    }
    void continueDetailsPreservesResumeProgress_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("progress");
        QTest::newRow("Emby-missing") << QString("Emby") << QString("missing");
        QTest::newRow("Jellyfin-zero") << QString("Jellyfin") << QString("zero");
        QTest::newRow("Emby-server") << QString("Emby") << QString("server");
        QTest::newRow("Jellyfin-failure") << QString("Jellyfin") << QString("failure");
    }
    void continueDetailsPreservesResumeProgress()
    {
        QFETCH(QString, type);
        QFETCH(QString, progress);
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        PlaybackInfoEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        const auto path = directory.filePath("continue.db");
        SessionRepository repository("continue-seed", path);
        QVERIFY(repository.initialize());
        QVERIFY(repository.saveSession(endpoint.session(type)));
        AppViewModel vm(nullptr, path);
        vm.initialize();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0); vm.serviceCardTransitionExpanded();
        QTRY_COMPARE(vm.currentView(), QString("home"));
        QTRY_VERIFY(!vm.loading());
        endpoint.holdDetails = true;
        MediaItem item;
        item.id = "movie-a"; item.name = "Movie A"; item.itemType = "Movie";
        item.playbackPositionTicks = 120 * 10'000'000LL; item.playedPercentage = 25.0;
        vm.continueItems()->setItems({item}); vm.openContinueItem(0);
        QTRY_COMPARE(endpoint.details.size(), 1);
        const bool serverProgress = progress == "server";
        const QJsonObject userData = progress == "missing" ? QJsonObject() : QJsonObject {
            {"PlaybackPositionTicks", serverProgress ? 240 * 10'000'000.0 : 0.0}, {"PlayedPercentage", serverProgress ? 50.0 : 0.0}};
        endpoint.releaseDetails(0, progress == "failure", userData);
        QTRY_VERIFY(!vm.loading());
        QCOMPARE(vm.selectedItemId(), item.id);
        if (progress == "failure") {
            QVERIFY(vm.hasError());
            QCOMPARE(vm.currentView(), QString("details"));
            return;
        }
        QVERIFY(!vm.hasError());
        QCOMPARE(vm.selectedItemPlayedPercentage(), serverProgress ? 50.0 : 25.0);
        vm.playSelectedItem();
        QTRY_COMPARE(endpoint.pending.size(), 1);
        endpoint.release(0);
        QTRY_COMPARE(vm.currentView(), QString("player"));
        QCOMPARE(vm.currentPlaybackStartSeconds(), serverProgress ? 240.0 : 120.0);
    }
    void detailActions_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<bool>("series");
        QTest::newRow("Emby-movie") << QString("Emby") << false;
        QTest::newRow("Jellyfin-series") << QString("Jellyfin") << true;
    }

    void detailActions()
    {
        QFETCH(QString, type);
        QFETCH(bool, series);
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        PlaybackInfoEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        const auto path = directory.filePath("details.db");
        SessionRepository repository("details-seed", path);
        QVERIFY(repository.initialize());
        QVERIFY(repository.saveSession(endpoint.session(type)));
        AppViewModel vm(nullptr, path);
        vm.initialize();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0);
        vm.serviceCardTransitionExpanded();
        QTRY_COMPARE(vm.currentView(), QString("home"));
        QTRY_VERIFY(!vm.loading());
        const bool emby = type == "Emby";
        MediaItem item;
        item.id = "movie-a";
        item.name = "A";
        item.itemType = series ? "Series" : "Movie";
        const QByteArray streams = R"("MediaStreams":[{"Type":"Video","Width":3840,"Height":2160,"Codec":"hevc","VideoRangeType":"DOVIWithHDR10",
            "AverageFrameRate":23.976025,"DisplayTitle":"4K HEVC Dolby Vision","BitRate":24500000,"Profile":"Main 10","Level":150,
            "AspectRatio":"16:9","IsInterlaced":false,"ColorPrimaries":"bt2020","ColorSpace":"bt2020nc","ColorTransfer":"smpte2084","PixelFormat":"yuv420p10le"},
            {"type":"audio","codec":"aac","language":"jpn","displayTitle":"Japanese AAC Stereo - Director commentary and production notes","channelLayout":"stereo","channels":2,"sampleRate":44100,"bitRate":192000},
            {"Type":"Subtitle","Language":"eng"},
            {"Type":"Audio","Codec":"eac3","ChannelLayout":"5.1","IsDefault":true,"IsExternal":false,"Language":"English",
             "DisplayTitle":"English EAC3 5.1","Title":"English","SampleRate":48000,"Channels":6,"BitRate":625000}])";
        const QByteArray progress = R"("RunTimeTicks":36000000000,"UserData":{"PlaybackPositionTicks":1200000000})";
        const QByteArray metadata = R"("CommunityRating":8.7,"OriginalTitle":"Original","PremiereDate":"2025-01-01T00:00:00Z")";
        const auto body = QByteArray(R"({"Id":"movie-a","Name":"A","Type":")") + item.itemType.toUtf8() + "\"," + metadata
            + (series ? QByteArray(R"(,"RecursiveItemCount":10,"UserData":{"UnplayedItemCount":4})") : "," + streams + "," + progress) + "}";
        auto& responses = endpoint.detailResponses;
        if (emby) responses["GET /Users/user/Items"] = "{\"Items\":[" + body + "]}";
        else responses["GET /Items/movie-a"] = body;
        responses["GET /Shows/movie-a/Seasons"] = R"({"Items":[{"Id":"s1","IndexNumber":1},{"Id":"s2","IndexNumber":2}]})";
        const auto episodes = QByteArray(R"({"Items":[{"Id":"ep2","Name":"Episode","Type":"Episode","SeriesId":"movie-a",
            "ParentId":"s2","ParentIndexNumber":2,"IndexNumber":2,)") + streams + "," + progress + "}]}";
        responses["GET /Shows/NextUp"] = episodes;
        responses["GET /Shows/movie-a/Episodes"] = episodes;
        vm.recommendedItems()->setItems({item});
        vm.openRecommendedItem(0);
        QTRY_VERIFY(!vm.loading());
        if (series) {
            QTRY_COMPARE(vm.seriesEpisodes()->count(), 1);
            QCOMPARE(vm.selectedSeasonId(), "s2");
            QCOMPARE(vm.detailInfo()["watched"].toInt(), 6);
            QCOMPARE(vm.detailInfo()["targetId"].toString(), "ep2");
        }
        QCOMPARE(vm.detailInfo()["position"].toInt(), 120);
        QCOMPARE(vm.detailInfo()["rating"].toString(), "8.7");
        QCOMPARE(vm.detailInfo()["original"].toString(), "Original");
        QVERIFY(vm.selectedItemMeta().contains("2025-01-01"));
        QCOMPARE(vm.detailInfo()["badges"].toStringList(), QStringList({"4K UHD", "Dolby Vision", "HEVC", "E-AC-3 5.1"}));
        const auto cards = vm.detailInfo()["streams"].toList();
        QCOMPARE(cards.size(), 3);
        QVERIFY(cards.at(0).toMap()["video"].toBool());
        QVERIFY(cards.at(1).toMap()["isDefault"].toBool());
        const auto fields = [](const QVariant& card) {
            QVariantMap values;
            const auto rows = card.toMap()["rows"].toList();
            for (const auto& entry : rows) {
                const auto row = entry.toMap();
                values.insert(row["label"].toString(), row.value("value", row["flag"]));
            }
            return values;
        };
        QCOMPARE(fields(cards.at(0))["player.frameRate"].toString(), "23.976 fps");
        QCOMPARE(fields(cards.at(0))["player.bitrate"].toString(), "24.5 Mbps");
        QCOMPARE(fields(cards.at(1))["stream.sampleRate"].toString(), "48000 Hz");
        QCOMPARE(fields(cards.at(1))["stream.external"], QVariant(false));
        QCOMPARE(fields(cards.at(2))["settings.language"].toString(), "jpn");
        QVERIFY(!fields(cards.at(2)).contains("stream.external"));
        const QString prefix = emby ? "/Users/user/" : "/User";
        responses["POST " + prefix + "FavoriteItems/movie-a"] = R"({"IsFavorite":true})";
        responses["DELETE " + prefix + "FavoriteItems/movie-a"] = R"({"IsFavorite":false})";
        vm.toggleFavorite();
        QTRY_VERIFY(vm.detailInfo()["favorite"].toBool());
        vm.toggleFavorite();
        QTRY_VERIFY(!vm.detailInfo()["favorite"].toBool());
        if (!series) {
            responses["POST " + prefix + "PlayedItems/movie-a"] = "error";
            vm.togglePlayed();
            QTRY_VERIFY(vm.hasError());
            QVERIFY(!vm.detailInfo()["played"].toBool());
            vm.restartSelectedItem();
            QTRY_COMPARE(endpoint.pending.size(), 1);
            endpoint.release(0, true);
            QTRY_VERIFY(!vm.loading());
            QCOMPARE(vm.detailInfo()["position"].toInt(), 120);
            vm.restartSelectedItem();
        } else {
            responses["POST " + prefix + "PlayedItems/movie-a"] = R"({"Played":true})";
            responses["DELETE " + prefix + "PlayedItems/movie-a"] = R"({"Played":false})";
            vm.togglePlayed();
            QTRY_VERIFY(vm.detailInfo()["played"].toBool());
            QCOMPARE(vm.detailInfo()["watched"].toInt(), 10);
            vm.togglePlayed();
            QTRY_VERIFY(!vm.detailInfo()["played"].toBool());
            QTRY_COMPARE(vm.seriesEpisodes()->count(), 1);
            vm.playSelectedItem();
        }
        QTRY_COMPARE(endpoint.pending.size(), series ? 1 : 2);
        endpoint.release(series ? 0 : 1);
        QTRY_COMPARE(vm.currentView(), QString("player"));
        QCOMPARE(vm.selectedItemId(), series ? "ep2" : "movie-a");
        QCOMPARE(vm.currentPlaybackStartSeconds(), series ? 120.0 : 0.0);
    }

    void httpsMediaServerPlaybackRoute_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<bool>("allowSelfSigned");
        QTest::addColumn<bool>("proxied");
        QTest::newRow("emby-public-trust") << QString("Emby") << false << true;
        QTest::newRow("jellyfin-public-trust") << QString("Jellyfin") << false << false;
        QTest::newRow("jellyfin-with-exception") << QString("Jellyfin") << true << true;
    }
    void videoOutputPreferencePersists()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath(QStringLiteral("video-output.db"));
        AppViewModel vm(nullptr, path);
        QVERIFY(!vm.preferVulkanVideoOutput());
        QSignalSpy changed(&vm, &AppViewModel::preferVulkanVideoOutputChanged);
        vm.setPreferVulkanVideoOutput(true);
        QCOMPARE(changed.count(), 1);
        vm.setPreferVulkanVideoOutput(true);
        QCOMPARE(changed.count(), 1);
        AppViewModel reopened(nullptr, path);
        QVERIFY(reopened.preferVulkanVideoOutput());
        reopened.setPreferVulkanVideoOutput(false);
        QVERIFY(!vm.preferVulkanVideoOutput());
    }

    void learnedVideoOutputPersists()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath(QStringLiteral("video-output-memory.db"));
        AppViewModel vm(nullptr, path);
        QVERIFY(vm.videoOutputMemory().isEmpty());
        QSignalSpy changed(&vm, &AppViewModel::videoOutputMemoryChanged);
        vm.setVideoOutputMemory(QStringLiteral("v1;abc123;vulkan"));
        vm.setVideoOutputMemory(QStringLiteral("v1;abc123;vulkan"));
        QCOMPARE(changed.count(), 1);
        AppViewModel reopened(nullptr, path);
        QCOMPARE(reopened.videoOutputMemory(), QStringLiteral("v1;abc123;vulkan"));
    }

    void playerSettingsAndHudMetricsPersist()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath(QStringLiteral("player-settings.db"));

        AppViewModel vm(nullptr, path);
        // Defaults: FPS + Network Speed, HW decoding enabled, smooth interpolation on, scale 1.0, remaining time on.
        QCOMPARE(vm.playerHudMetrics(), (QStringList { QStringLiteral("fps"), QStringLiteral("network") }));
        QVERIFY(vm.playerHudMetricEnabled(QStringLiteral("fps")));
        QVERIFY(vm.playerHudMetricEnabled(QStringLiteral("network")));
        QVERIFY(!vm.playerHudMetricEnabled(QStringLiteral("cpu")));
        QVERIFY(vm.playerHardwareDecoding());
        QVERIFY(vm.playerSmoothInterpolation());
        QCOMPARE(vm.playerSubtitleScale(), 1.0);
        QVERIFY(vm.playerShowRemainingTime());
        QVERIFY(!vm.playerHudAlwaysVisible());

        // Toggle metrics in arbitrary order; stored list follows canonical order and persists.
        QSignalSpy hudSpy(&vm, &AppViewModel::playerHudMetricsChanged);
        vm.togglePlayerHudMetric(QStringLiteral("clock"));
        vm.togglePlayerHudMetric(QStringLiteral("cpu"));
        vm.togglePlayerHudMetric(QStringLiteral("cache"));
        vm.togglePlayerHudMetric(QStringLiteral("network")); // disable network
        QCOMPARE(hudSpy.count(), 4);
        const QStringList expectedOrder {
            QStringLiteral("fps"),
            QStringLiteral("cpu"),
            QStringLiteral("cache"),
            QStringLiteral("clock"),
        };
        QCOMPARE(vm.playerHudMetrics(), expectedOrder);

        // Update general player preferences with clamping checks.
        QSignalSpy settingsSpy(&vm, &AppViewModel::playerSettingsChanged);
        vm.setPlayerHardwareDecoding(false);
        vm.setPlayerSmoothInterpolation(false);
        vm.setPlayerSubtitleScale(1.45);
        vm.setPlayerShowRemainingTime(false);
        vm.setPlayerHudAlwaysVisible(true);
        QCOMPARE(settingsSpy.count(), 5);

        {
            AppViewModel reopened(nullptr, path);
            QCOMPARE(reopened.playerHudMetrics(), expectedOrder);
            QVERIFY(!reopened.playerHardwareDecoding());
            QVERIFY(!reopened.playerSmoothInterpolation());
            QCOMPARE(reopened.playerSubtitleScale(), 1.45);
            QVERIFY(!reopened.playerShowRemainingTime());
            QVERIFY(reopened.playerHudAlwaysVisible());

            // Clearing all HUD metrics must persist an empty list (not revert to default).
            reopened.setPlayerHudMetrics({});
            QVERIFY(reopened.playerHudMetrics().isEmpty());
        }

        {
            AppViewModel emptyReopened(nullptr, path);
            QVERIFY(emptyReopened.playerHudMetrics().isEmpty());
            emptyReopened.resetPlayerHudMetrics();
            QCOMPARE(emptyReopened.playerHudMetrics(),
                     (QStringList { QStringLiteral("fps"), QStringLiteral("network") }));
        }
    }

    void httpsMediaServerPlaybackRoute()
    {
        QFETCH(QString, type);
        QFETCH(bool, allowSelfSigned);
        QFETCH(bool, proxied);
        QVERIFY(QSslSocket::supportsSsl());
        QFile certificateFile(QStringLiteral(VIBEPLAYER_SOURCE_DIR "/tests/data/tls/valid.pem"));
        QFile privateKeyFile(QStringLiteral(VIBEPLAYER_SOURCE_DIR "/tests/data/tls/test-key.pem"));
        QVERIFY(certificateFile.open(QIODevice::ReadOnly));
        QVERIFY(privateKeyFile.open(QIODevice::ReadOnly));
        const auto originalTls = QSslConfiguration::defaultConfiguration();
        const auto restoreTls = qScopeGuard([&] { QSslConfiguration::setDefaultConfiguration(originalTls); });
        auto trustedTls = originalTls;
        PlaybackInfoEndpoint endpoint;
        endpoint.certificate = QSslCertificate(&certificateFile);
        endpoint.privateKey = QSslKey(&privateKeyFile, QSsl::Rsa);
        QVERIFY(!endpoint.certificate.isNull());
        QVERIFY(!endpoint.privateKey.isNull());
        trustedTls.addCaCertificate(endpoint.certificate);
        QSslConfiguration::setDefaultConfiguration(trustedTls);
        QVERIFY(LocalTlsTest::listen(endpoint));

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("https-playback.db");
        SessionRepository repository("https-playback-seed", path);
        QVERIFY(repository.initialize());
        auto session = endpoint.session(type);
        session.server.trustSelfSignedCertificate = allowSelfSigned;
        QVERIFY(repository.saveSession(session));
        AppViewModel vm(nullptr, path);
        vm.setAutomaticUpdateCheck(false);
        vm.initialize();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0);
        vm.serviceCardTransitionExpanded();
        QTRY_COMPARE(vm.currentView(), QString("home"));
        QTRY_VERIFY(!vm.loading());
        MediaItem item;
        item.id = "movie-a";
        item.name = "Movie A";
        vm.items()->setItems({item});
        vm.openItem(0);
        QTRY_VERIFY(!vm.loading());
        vm.playSelectedItem();
        QTRY_COMPARE(endpoint.pending.size(), 1);
        endpoint.release(0);
        QTRY_COMPARE(vm.currentView(), QString("player"));
        const auto url = vm.currentPlaybackUrl();
        if (!proxied) {
            QCOMPARE(url.scheme(), QString("https"));
            QCOMPARE(url.host(), QString("localhost"));
            return;
        }

        QCOMPARE(url.scheme(), QString("http"));
        QCOMPARE(url.host(), QString("127.0.0.1"));
        QVERIFY(!url.hasQuery());
        QNetworkAccessManager network;
        QNetworkRequest request(url);
        request.setRawHeader("Range", "bytes=0-4");
        auto* reply = network.get(request);
        QTRY_VERIFY(reply->isFinished());
        QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 206);
        QCOMPARE(reply->readAll(), QByteArray("media"));
        QCOMPARE(endpoint.streamRequests.size(), 1);
        QVERIFY(endpoint.streamRequests.front().contains("api_key=test-token"));
        QVERIFY(endpoint.streamRequests.front().toLower().contains("range: bytes=0-4"));
        QVERIFY(!endpoint.streamRequests.front().contains("Authorization: Basic"));
        vm.closePlayerToDetails();
        auto* revoked = network.get(request);
        QTRY_VERIFY(revoked->isFinished());
        QCOMPARE(revoked->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 404);
        QCOMPARE(endpoint.streamRequests.size(), 1);
    }
    void stalePlaybackInfoAfterNavigation_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("destination");
        QTest::addColumn<bool>("fail");
        QTest::newRow("Emby-back-success") << QString("Emby") << QString("back") << false;
        QTest::newRow("Jellyfin-settings-error") << QString("Jellyfin") << QString("settings") << true;
        QTest::newRow("Emby-cancel-success") << QString("Emby") << QString("cancel") << false;
        QTest::newRow("Jellyfin-local-error") << QString("Jellyfin") << QString("local") << true;
        QTest::newRow("Emby-encrypted-local-success") << QString("Emby") << QString("encrypted-local") << false;
        QTest::newRow("Jellyfin-link-success") << QString("Jellyfin") << QString("link") << false;
    }
    void stalePlaybackInfoAfterNavigation()
    {
        QFETCH(QString, type);
        QFETCH(QString, destination);
        QFETCH(bool, fail);
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        PlaybackInfoEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        const auto session = endpoint.session(type);
        const auto path = directory.filePath("playback.db");
        SessionRepository repository("playback-seed", path);
        QVERIFY(repository.initialize());
        QVERIFY(repository.saveSession(session));
        AppViewModel vm(nullptr, path);
        vm.initialize();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0);
        vm.serviceCardTransitionExpanded();
        QTRY_COMPARE(vm.currentView(), QString("home"));
        QTRY_VERIFY(!vm.loading());
        MediaItem item;
        item.id = "movie-a"; item.name = "Movie A"; item.itemType = "Movie";
        vm.items()->setItems({item});
        vm.openItem(0);
        QTRY_VERIFY(!vm.loading());
        QCOMPARE(vm.selectedItemId(), item.id);
        vm.playSelectedItem();
        QVERIFY2(!vm.hasError(), qPrintable(vm.errorMessage()));
        QTRY_COMPARE(endpoint.pending.size(), 1);
        QVERIFY(vm.loading());
        std::optional<TsslWorkerGate> workerGate;
        if (destination == "back") vm.mediaDetailsBack();
        else if (destination == "settings") vm.openSettings();
        else if (destination == "cancel") vm.cancelPendingHistoryReplay();
        else if (destination == "local" || destination == "encrypted-local") {
            QFile file(directory.filePath(destination == "local" ? "local.mp4" : "encrypted.m3u8s"));
            QVERIFY(file.open(QIODevice::WriteOnly)); file.write("fixture"); file.close();
            if (destination == "encrypted-local") workerGate.emplace();
            QVERIFY(vm.openDroppedLocalVideo(QUrl::fromLocalFile(file.fileName()), 0.0));
        } else if (destination == "link") {
            vm.setLinkPlaybackAddress("https://example.invalid/new.mp4");
            QVERIFY(vm.playLink());
        } else vm.openLocalPlaybackForVerification(QUrl::fromLocalFile(directory.filePath("verify.mp4")));
        QCOMPARE(vm.loading(), destination == "encrypted-local");
        const auto view = vm.currentView();
        const auto playbackUrl = vm.currentPlaybackUrl();
        const auto selectedId = vm.selectedItemId();
        QSignalSpy changed(&vm, &AppViewModel::playbackChanged);
        endpoint.release(0, fail);
        QTest::qWait(80);
        QCOMPARE(vm.currentView(), view);
        QCOMPARE(vm.currentPlaybackUrl(), playbackUrl);
        QCOMPARE(vm.selectedItemId(), selectedId);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(vm.loading(), destination == "encrypted-local");
        QVERIFY(!vm.hasError());
        if (workerGate) {
            workerGate->release();
            QTRY_VERIFY(!vm.loading());
            QVERIFY(vm.hasError()); // Only the new preparation may surface its invalid-file error.
            QVERIFY(vm.currentPlaybackUrl().isEmpty());
            return;
        }
        vm.reportPlaybackStarted();
        QTest::qWait(20);
        QVERIFY(endpoint.reports.isEmpty()); // A late media-server result must not change the origin.
    }
    void latestPlaybackInfoWins_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<bool>("oldFirst");
        QTest::addColumn<bool>("sameItem");
        QTest::addColumn<bool>("fail");
        QTest::addColumn<bool>("latestFails");
        QTest::newRow("Emby-oldFirst-diffItem-success") << QString("Emby") << true << false << false << false;
        QTest::newRow("Jellyfin-newFirst-sameItem-error") << QString("Jellyfin") << false << true << true << false;
        QTest::newRow("Emby-oldFirst-sameItem-error") << QString("Emby") << true << true << true << false;
        QTest::newRow("Jellyfin-latest-error") << QString("Jellyfin") << false << false << false << true;
    }
    void latestPlaybackInfoWins()
    {
        QFETCH(QString, type);
        QFETCH(bool, oldFirst);
        QFETCH(bool, sameItem);
        QFETCH(bool, fail);
        QFETCH(bool, latestFails);
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        PlaybackInfoEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        const auto session = endpoint.session(type);
        const auto path = directory.filePath("playback.db");
        SessionRepository repository("playback-seed", path);
        QVERIFY(repository.initialize());
        QVERIFY(repository.saveSession(session));
        AppViewModel vm(nullptr, path);
        vm.initialize();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0);
        vm.serviceCardTransitionExpanded();
        QTRY_COMPARE(vm.currentView(), QString("home"));
        QTRY_VERIFY(!vm.loading());
        MediaItem item;
        item.id = "movie-a"; item.name = "Movie A"; item.itemType = "Movie";
        vm.items()->setItems({item}); vm.openItem(0);
        QTRY_VERIFY(!vm.loading());
        vm.playSelectedItem();
        QVERIFY2(!vm.hasError(), qPrintable(vm.errorMessage()));
        QTRY_COMPARE(endpoint.pending.size(), 1);
        if (!sameItem) {
            item.id = "movie-b";
            vm.items()->setItems({item}); vm.openItem(0);
            QTRY_VERIFY(!vm.loading());
        }
        vm.playSelectedItem();
        QTRY_COMPARE(endpoint.pending.size(), 2);
        if (oldFirst) {
            endpoint.release(0, fail);
            QTest::qWait(80);
            QVERIFY(vm.loading());
            QCOMPARE(vm.currentView(), QString("details"));
            QVERIFY(vm.currentPlaybackUrl().isEmpty());
            QVERIFY(!vm.hasError());
        }
        endpoint.release(1, latestFails);
        if (latestFails) {
            QTRY_VERIFY(vm.hasError());
            QVERIFY(!vm.loading());
            const auto message = vm.errorMessage();
            endpoint.release(0);
            QTest::qWait(80);
            QCOMPARE(vm.currentView(), QString("details"));
            QVERIFY(vm.currentPlaybackUrl().isEmpty());
            QCOMPARE(vm.errorMessage(), message);
            QVERIFY(endpoint.reports.isEmpty());
            return;
        }
        QTRY_COMPARE(vm.currentView(), QString("player"));
        QVERIFY(!vm.loading());
        const auto playbackUrl = vm.currentPlaybackUrl();
        QVERIFY(playbackUrl.path().contains(item.id));
        QCOMPARE(QUrlQuery(playbackUrl).queryItemValue("MediaSourceId"), QString("source-1"));
        if (!oldFirst) {
            endpoint.release(0, fail);
            QTest::qWait(80);
            QCOMPARE(vm.currentPlaybackUrl(), playbackUrl);
            QVERIFY(!vm.hasError());
        }
        vm.reportPlaybackStarted();
        QTRY_COMPARE(endpoint.reports.size(), 1);
        const auto report = endpoint.reports.front();
        QCOMPARE(report.value("ItemId").toString(), item.id);
        QCOMPARE(report.value("MediaSourceId").toString(), QString("source-1"));
        QCOMPARE(report.value("PlaySessionId").toString(), QString("session-1"));
    }
    void localM3u8sPackagingWithoutRemoteSettings_data()
    {
        QTest::addColumn<QString>("format");
        QTest::addColumn<bool>("staleTemporary");
        QTest::newRow("first-run-single-file") << QStringLiteral("m3u8sp") << false;
        QTest::newRow("stale-webdav-directory-format") << QStringLiteral("m3u8s") << true;
    }
    void localM3u8sPackagingWithoutRemoteSettings()
    {
        QFETCH(QString, format);
        QFETCH(bool, staleTemporary);
        const auto ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
        if (ffmpeg.isEmpty()) QSKIP("Requires FFmpeg for local packaging");
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto output = directory.filePath(QStringLiteral("本地输出"));
        QVERIFY(QDir().mkpath(output));
        const auto video = directory.filePath(QStringLiteral("视频.mp4"));
        QProcess generator;
        generator.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=25",
            "-t", "2", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-y", video});
        QVERIFY(generator.waitForFinished(10000));
        QCOMPARE(generator.exitCode(), 0);
        QSettings settings(QSettings::IniFormat, QSettings::UserScope,
            QStringLiteral("vibePlayerQT"), QStringLiteral("vibePlayerQT"));
        settings.setValue("m3u8s/outputMode", "local");
        settings.setValue("m3u8s/outputDirectory", output);
        settings.setValue("m3u8s/temporaryDirectory", staleTemporary ? directory.filePath("missing-remote-temp") : QString());
        settings.setValue("m3u8s/webDavServiceId", QString());
        settings.setValue("m3u8s/webDavPath", QString());
        settings.setValue("m3u8s/fallbackDirectory", directory.filePath("missing-fallback"));
        settings.setValue("m3u8s/ffmpegExecutable", ffmpeg);
        settings.setValue("m3u8s/containerFormat", format);
        settings.setValue("m3u8s/videoEncoding", "copy");
        settings.setValue("m3u8s/audioEncoding", "copy");
        settings.sync();

        AppViewModel vm(nullptr, directory.filePath("packaging.db"));
        vm.initialize();
        vm.openM3u8sManager();
        QTRY_VERIFY(vm.m3u8sFfmpegAvailable());
        QVERIFY(vm.m3u8sWebDavServiceId().isEmpty());
        QVERIFY(vm.m3u8sWebDavPath().isEmpty());
        vm.addM3u8sVideoSource(QUrl::fromLocalFile(video));
        QVERIFY2(vm.createM3u8sFromSelectedSources(), qPrintable(vm.errorMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(!vm.m3u8sPackaging(), 10000);
        QVERIFY2(!vm.hasError(), qPrintable(vm.errorMessage()));
        const auto packages = profile.store().listPackages();
        QVERIFY(packages);
        QCOMPARE(packages->size(), size_t(1));
        const QDir outputDirectory(output);
        if (format == "m3u8sp") QCOMPARE(outputDirectory.entryList({"*.m3u8sp"}, QDir::Files).size(), 1);
        else QCOMPARE(outputDirectory.entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
        QVERIFY(outputDirectory.entryList({"vibe-m3u8s-*"}, QDir::Dirs).isEmpty());

        vm.setM3u8sOutputMode("webdav");
        vm.addM3u8sVideoSource(QUrl::fromLocalFile(video));
        QVERIFY(!vm.createM3u8sFromSelectedSources());
        QVERIFY(vm.hasError());
        QVERIFY(!vm.m3u8sPackaging());
        QCOMPARE(vm.m3u8sSelectedSources().size(), 1);
        QTRY_VERIFY(!vm.tsslPackagesLoading());
    }
    void tsslBackupFormatPersistsAndDefaultsToZip()
    {
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        AppViewModel vm(nullptr, directory.filePath(QStringLiteral("format.db")));
        QCOMPARE(vm.tsslBackupFormat(), QStringLiteral("zip"));
        QSignalSpy changed(&vm, &AppViewModel::tsslBackupChanged);
        vm.setTsslBackupFormat(QStringLiteral("files"));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(WorkflowSettings::snapshot().value(QStringLiteral("tsslBackup/format")).toString(), QStringLiteral("files"));
        AppViewModel reopened(nullptr, directory.filePath(QStringLiteral("reopened.db")));
        reopened.initialize();
        QCOMPARE(reopened.tsslBackupFormat(), QStringLiteral("files"));
        reopened.setTsslBackupFormat(QStringLiteral("zip"));
        QCOMPARE(WorkflowSettings::snapshot().value(QStringLiteral("tsslBackup/format")).toString(), QStringLiteral("zip"));
        QTRY_VERIFY(!reopened.tsslPackagesLoading());
        QVERIFY(!reopened.hasError());
    }
    void desktopAndCliShareStreamPreferenceAndSegmentDuration()
    {
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        QVERIFY(WorkflowSettings::set("m3u8s/segmentDuration","4"));
        QVERIFY(WorkflowSettings::set("iptv/streamPreference","dataSaver"));
        AppViewModel vm(nullptr,directory.filePath("shared-settings.db"));
        vm.initialize();
        QCOMPARE(vm.m3u8sSegmentDuration(),4);
        QCOMPARE(vm.iptvStreamPreference(),QString("dataSaver"));
        vm.setM3u8sSegmentDuration(8);
        vm.setIptvStreamPreference("quality");
        const auto snapshot = WorkflowSettings::snapshot();
        QCOMPARE(snapshot.value("m3u8s/segmentDuration").toInt(),8);
        QCOMPARE(snapshot.value("iptv/streamPreference").toString(),QString("quality"));
        QTRY_VERIFY(!vm.tsslPackagesLoading());
    }
    void tsslLocalZipBackupAndMixedLegacyRestore()
    {
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto store = profile.store();
        const auto first = tsslFixture('B');
        const auto second = tsslFixture('D');
        QVERIFY(store.savePackage(first));
        QVERIFY(store.savePackage(second));
        const auto backupDirectory = directory.filePath(QStringLiteral("备份 ZIP"));
        QVERIFY(QDir().mkpath(backupDirectory));
        AppViewModel vm(nullptr, directory.filePath(QStringLiteral("backup.db")));
        vm.setLanguageMode(QStringLiteral("en_US"));
        vm.setTsslBackupTarget(QStringLiteral("local"));
        vm.setTsslBackupLocalPath(backupDirectory);
        QStringList states;
        connect(&vm, &AppViewModel::tsslBackupChanged, &vm, [&] { states.append(vm.tsslBackupStatus()); });
        QSignalSpy notices(&vm, &AppViewModel::tsslOperationNoticeRequested);
        vm.backupTsslToConfiguredTarget();
        QVERIFY(vm.tsslBackupRunning());
        QVERIFY(vm.tsslBackupCancelable());
        vm.backupTsslToConfiguredTarget(); // Repeated clicks cannot publish a second archive.
        QTRY_VERIFY(!vm.tsslBackupRunning());
        QVERIFY2(!vm.hasError(), qPrintable(vm.errorMessage()));
        const auto backupFiles = TsslBackupArchive::discover(backupDirectory);
        QCOMPARE(backupFiles.size(), 1);
        QVERIFY(backupFiles.front().endsWith(QStringLiteral(".zip")));
        QVERIFY(std::ranges::any_of(states, [](const QString& state) { return state.contains(QStringLiteral("Compressing")); }));
        QCOMPARE(notices.size(), 1);
        QVERIFY(vm.tsslBackupStatus().contains(QStringLiteral("2 TSSL packages")));

        // A pre-existing independent-file backup remains discoverable beside ZIP.
        const auto legacyFile = QDir(backupDirectory).filePath(QStringLiteral("legacy.tssl"));
        QVERIFY(store.exportByRootDigest(first.rootManifestDigest, legacyFile));
        QVERIFY(store.deleteByRootDigest(first.rootManifestDigest));
        QVERIFY(store.deleteByRootDigest(second.rootManifestDigest));
        states.clear();
        vm.restoreTsslBackup();
        QVERIFY(vm.tsslBackupRunning());
        QVERIFY(vm.tsslBackupCancelable());
        QTRY_VERIFY(!vm.tsslBackupRunning());
        QVERIFY2(!vm.hasError(), qPrintable(vm.errorMessage()));
        QCOMPARE(notices.size(), 2);
        QVERIFY(vm.tsslBackupStatus().contains(QStringLiteral("Restored 2 TSSL packages (1 already existed, 0 failed)")));
        QVERIFY(std::ranges::any_of(states, [](const QString& state) { return state.contains(QStringLiteral("Extracting")); }));
        QVERIFY(std::ranges::any_of(states, [](const QString& state) { return state.contains(QStringLiteral("Importing")); }));
        const auto restored = store.listPackages();
        QVERIFY(restored);
        QCOMPARE(restored->size(), size_t(2));
        const auto restoredFirst = store.packageForRootDigest(first.rootManifestDigest);
        const auto restoredSecond = store.packageForRootDigest(second.rootManifestDigest);
        QVERIFY(restoredFirst && restoredFirst->has_value());
        QVERIFY(restoredSecond && restoredSecond->has_value());
        QCOMPARE((**restoredFirst).toJson(), first.toJson());
        QCOMPARE((**restoredSecond).toJson(), second.toJson());
        QTRY_VERIFY(!vm.tsslPackagesLoading());

        const auto independentDirectory = directory.filePath(QStringLiteral("legacy"));
        vm.setTsslBackupLocalPath(independentDirectory);
        vm.setTsslBackupFormat(QStringLiteral("files"));
        vm.backupTsslToConfiguredTarget();
        QTRY_VERIFY(!vm.tsslBackupRunning());
        QVERIFY(!vm.hasError());
        const auto independentFiles = TsslBackupArchive::discover(independentDirectory);
        QCOMPARE(independentFiles.size(), 2);
        for (const auto& file : independentFiles) QVERIFY(file.endsWith(QStringLiteral(".tssl")));
    }
    void tsslLocalWorkersCancelWithoutBlockingOrPublishing()
    {
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(profile.store().savePackage(tsslFixture('B')));
        const auto backupDirectory = directory.filePath(QStringLiteral("cancel-backup"));
        AppViewModel vm(nullptr, directory.filePath(QStringLiteral("cancel.db")));
        vm.setLanguageMode(QStringLiteral("en_US"));
        vm.setTsslBackupTarget(QStringLiteral("local"));
        vm.setTsslBackupLocalPath(backupDirectory);
        {
            TsslWorkerGate gate;
            vm.backupTsslToConfiguredTarget();
            QVERIFY(vm.tsslBackupRunning());
            QVERIFY(vm.tsslBackupCancelable());
            int heartbeats = 0;
            QTimer timer;
            connect(&timer, &QTimer::timeout, [&] { ++heartbeats; });
            timer.start(5);
            vm.cancelTsslBackup();
            QVERIFY(vm.tsslBackupRunning()); // Busy until the worker has observed cancellation.
            QVERIFY(!vm.tsslBackupCancelable());
            vm.backupTsslToConfiguredTarget();
            QTRY_VERIFY_WITH_TIMEOUT(heartbeats >= 2, 1000);
            QVERIFY(vm.tsslBackupRunning());
            gate.release();
            QTRY_VERIFY(!vm.tsslBackupRunning());
        }
        QCOMPARE(vm.tsslBackupStatus(), QStringLiteral("TSSL backup canceled"));
        QVERIFY(!vm.hasError());
        QVERIFY(TsslBackupArchive::discover(backupDirectory).isEmpty());
        vm.backupTsslToConfiguredTarget();
        QTRY_VERIFY(!vm.tsslBackupRunning());
        QVERIFY(!vm.hasError());
        QCOMPARE(TsslBackupArchive::discover(backupDirectory).size(), 1);
        {
            TsslWorkerGate gate;
            vm.restoreTsslBackup();
            QVERIFY(vm.tsslBackupRunning());
            QVERIFY(vm.tsslBackupCancelable());
            vm.cancelTsslBackup();
            QVERIFY(vm.tsslBackupRunning());
            QVERIFY(!vm.tsslBackupCancelable());
            gate.release();
            QTRY_VERIFY(!vm.tsslBackupRunning());
        }
        QCOMPARE(vm.tsslBackupStatus(), QStringLiteral("TSSL restore canceled"));
        QVERIFY(!vm.hasError());
    }
    void tsslRemoteRestoreCanCancelFromInitialStatusSignal()
    {
        if (!CredentialStore::isAvailable()) QSKIP("Secure password store is unavailable");
        TsslViewModelProfile profile;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QTcpServer endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost));
        int connections = 0;
        connect(&endpoint, &QTcpServer::newConnection, [&] { ++connections; });
        const auto serviceId = QStringLiteral("tssl-restore-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto saved = CredentialStore::savePassword(serviceId, QStringLiteral("tester"), QStringLiteral("fixture"));
        QVERIFY(saved);
        const auto cleanupCredential = qScopeGuard([&] { static_cast<void>(CredentialStore::deletePassword(serviceId)); });
        auto service = card(serviceId);
        service.server.baseUrl = QStringLiteral("http://127.0.0.1:%1/").arg(endpoint.serverPort());
        AppViewModel vm(nullptr, directory.filePath(QStringLiteral("reentrant-cancel.db")));
        vm.setLanguageMode(QStringLiteral("en_US"));
        vm.services()->setCards({service});
        vm.setTsslBackupTarget(QStringLiteral("webdav"));
        vm.setTsslBackupWebDavServiceId(serviceId);
        bool canceled = false;
        connect(&vm, &AppViewModel::tsslBackupChanged, &vm, [&] {
            if (!canceled && vm.tsslBackupRunning() && vm.tsslBackupCancelable()) {
                canceled = true;
                vm.cancelTsslBackup();
            }
        });
        vm.restoreTsslBackup();
        QVERIFY(canceled);
        QVERIFY(!vm.tsslBackupRunning());
        QVERIFY(!vm.tsslBackupCancelable());
        QCOMPARE(vm.tsslBackupStatus(), QStringLiteral("TSSL restore canceled"));
        QTest::qWait(20);
        QCOMPARE(connections, 0);
        QVERIFY(!vm.hasError());
    }
    void mergedIptvPlaybackSelectsRoutesAndPersistsActualInformation()
    {
        QTemporaryDir temporary;
        const auto path = temporary.filePath("multisource.db");
        SessionRepository repository("iptv_multisource_fixture", path);
        QVERIFY(repository.initialize());
        ServerConfig server {.id = "multi", .name = "Multiple routes", .baseUrl = "test.m3u",
            .username = "", .serviceType = ServiceType::IPTV};
        IptvPlaylist playlist {"p", "multi", "TV", "LocalFile", "test.m3u", "test.m3u", "2026-10-12"};
        const auto now = QDateTime::currentDateTimeUtc();
        IptvChannel hd {.id = "old-hd", .name = "Channel", .groupName = "News", .streamUrl = "https://test/hd"};
        hd.streamInfo = {{.url = hd.streamUrl, .available = true, .width = 1920, .height = 1080,
            .bitrate = 5'000'000, .checkedAt = now}};
        auto sd = hd;
        sd.id = "old-sd";
        sd.streamUrl = "https://test/sd";
        sd.streamInfo = {{.url = sd.streamUrl, .available = true, .width = 640, .height = 360,
            .bitrate = 1'000'000, .checkedAt = now}};
        QVERIFY(repository.saveIptvPlaylist(server, playlist, {hd, sd}));
        AppViewModel vm(nullptr, path);
        vm.backToServices();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0);
        QTRY_COMPARE(vm.currentView(), QString("iptv"));
        QCOMPARE(vm.iptvChannels()->count(), 1);
        QCOMPARE(vm.iptvChannels()->channelAt(0)->streamUrls.size(), 2);
        vm.setIptvStreamPreference("dataSaver");
        vm.playIptvChannel(0);
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/sd"));
        vm.reportIptvPlaybackInfo(vm.currentIptvChannelId(), "854x480", "h264", "1.2 Mbps");
        // Reset/stale notifications must not erase valid playback information.
        vm.reportIptvPlaybackInfo(vm.currentIptvChannelId(), "", "", "");
        vm.reportIptvPlaybackInfo("old-sd", "1x1", "wrong", "0");
        QCOMPARE(vm.iptvChannels()->channelAt(0)->width, 854);
        auto corrected = [&] {
            const auto loaded = repository.loadIptvChannels("multi");
            if (!loaded || loaded->empty()) return false;
            const auto& infos = loaded->front().streamInfo;
            const auto info = std::ranges::find(infos, QString("https://test/sd"), &IptvStreamInfo::url);
            return info != infos.end() && info->width == 854 && info->bitrate == 1'200'000
                && info->state == "playback";
        };
        QTRY_VERIFY_WITH_TIMEOUT(corrected(), 5000);
        vm.setIptvStreamPreference("quality");
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/sd")); // No disruption mid-playback.
        vm.playIptvChannel(0);
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/hd"));
        const auto streams = vm.iptvPlaybackStreams();
        QCOMPARE(streams.size(), 2);
        const auto hdId = streams[0].toMap().value("id").toString();
        const auto sdId = streams[1].toMap().value("id").toString();
        QVERIFY(!streams[0].toMap().contains("url"));
        QVERIFY(!streams[0].toMap().value("detail").toString().contains("https://"));
        vm.switchIptvPlaybackStream("invalid-menu-id");
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/hd"));
        vm.reportPlaybackError("Unable to load external subtitle: missing file");
        QVERIFY(vm.hasError()); // Unrelated errors must not initiate failover.
        vm.clearError();
        vm.reportPlaybackError("Playback failed: HTTP 404");
        QVERIFY(!vm.hasError());
        vm.reportPlaybackEnded(0.0, false, true);
        QTRY_COMPARE(vm.currentPlaybackUrl(), QUrl("https://test/sd"));
        QVERIFY(!vm.hasError());
        vm.reportPlaybackEnded(1.0, false, false); // Stop/replacement is not failure.
        QTest::qWait(20);
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/sd"));
        vm.reportPlaybackEnded(1.0, true, false); // Normal EOF is not failure.
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/sd"));
        vm.reportPlaybackError("Playback failed: disconnected");
        vm.reportPlaybackEnded(0.0, false, true);
        QVERIFY(vm.hasError());
        const auto exhaustedUrl = vm.currentPlaybackUrl();
        QTest::qWait(50);
        QCOMPARE(vm.currentPlaybackUrl(), exhaustedUrl); // Never cycle endlessly.
        vm.switchIptvPlaybackStream(hdId); // Explicit retry starts a new attempt round.
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/hd"));
        QVERIFY(!vm.hasError());
        vm.reportPlaybackEnded(0.0, false, true);
        vm.switchIptvPlaybackStream(sdId); // Supersede a queued automatic retry.
        QTest::qWait(50);
        QCOMPARE(vm.currentPlaybackUrl(), QUrl("https://test/sd"));
        vm.switchIptvPlaybackStream(hdId);
        auto* startupTimeout = vm.findChild<QTimer*>("iptvStartupTimeout");
        QVERIFY(startupTimeout);
        QVERIFY(startupTimeout->isActive());
        QVERIFY(QMetaObject::invokeMethod(startupTimeout, "timeout"));
        QTRY_COMPARE(vm.currentPlaybackUrl(), QUrl("https://test/sd"));
        vm.reportPlaybackStarted();
        QVERIFY(!startupTimeout->isActive());
        vm.switchIptvPlaybackStream(hdId);
        vm.reportPlaybackEnded(0.0, false, true);
        vm.closePlayerToDetails();
        QTest::qWait(20);
        QVERIFY(vm.currentPlaybackUrl().isEmpty());
        QVERIFY(vm.iptvPlaybackStreams().isEmpty());
    }
    void iptvImportKeepsEventLoopRunningAndPreservesANewEditor_data()
    {
        QTest::addColumn<bool>("replaceEditor");
        QTest::newRow("complete-import") << false;
        QTest::newRow("new-editor-during-import") << true;
    }
    void iptvImportKeepsEventLoopRunningAndPreservesANewEditor()
    {
        QFETCH(bool, replaceEditor);
        QTemporaryDir temporary;
        const auto databasePath = temporary.filePath("import.db");
        SessionRepository repository("iptv_import_fixture", databasePath);
        QVERIFY(repository.initialize());
        AppViewModel vm(nullptr, databasePath);
        QFile source(temporary.filePath("channels.m3u"));
        QVERIFY(source.open(QIODevice::WriteOnly));
        source.write("#EXTM3U\n");
        for (int i = 0; i < 100; ++i)
            source.write(QString("#EXTINF:-1,Channel %1\nhttp://127.0.0.1:1/%1.ts\n").arg(i).toUtf8());
        source.close();
        vm.beginAddServiceCard();
        vm.setServiceType("IPTV");
        vm.setServerName("Imported channels");
        vm.setIptvFilePath(source.fileName());
        {
            auto locked = QSqlDatabase::addDatabase("QSQLITE", "iptv_import_lock");
            locked.setDatabaseName(databasePath);
            QVERIFY(locked.open());
            QSqlQuery query(locked);
            QVERIFY(query.exec("BEGIN IMMEDIATE"));
            vm.saveServiceCard();
            vm.saveServiceCard(); // A second click cannot start a competing import.
            QVERIFY(vm.loading());
            int heartbeats = 0;
            QTimer timer;
            connect(&timer, &QTimer::timeout, [&] { ++heartbeats; });
            timer.start(10);
            QTRY_VERIFY_WITH_TIMEOUT(heartbeats >= 3, 1000);
            QVERIFY(vm.loading());
            if (replaceEditor) {
                vm.beginAddServiceCard();
                vm.setServiceType("IPTV");
                vm.setServerName("Next playlist");
                vm.setIptvFilePath(source.fileName());
            }
            QVERIFY(query.exec("COMMIT"));
            locked.close();
        }
        QSqlDatabase::removeDatabase("iptv_import_lock");
        QTRY_VERIFY(!vm.loading());
        QTRY_COMPARE(vm.services()->count(), 1);
        auto channels = repository.loadIptvChannels(vm.services()->cardAt(0)->server.id);
        QVERIFY(channels);
        QCOMPARE(channels->size(), size_t{100});
        QVERIFY(!vm.hasError());
        if (replaceEditor) {
            QCOMPARE(vm.serverName(), QString("Next playlist"));
            QCOMPARE(vm.iptvFilePath(), source.fileName());
        } else {
            QVERIFY(vm.iptvFilePath().isEmpty());
        }
    }
    void iptvMenuProbesAllRoutesAndReusesCache()
    {
        QTcpServer endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost));
        int requests = 0;
        connect(&endpoint, &QTcpServer::newConnection, &endpoint, [&] {
            while (auto* socket = endpoint.nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                    auto data = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", data);
                    if (!data.contains("\r\n\r\n") || socket->property("handled").toBool()) return;
                    socket->setProperty("handled", true);
                    ++requests;
                    const auto index = data.split(' ').value(1).mid(1).toInt();
                    const auto body = QString("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=%1,RESOLUTION=%2x%3\nvideo%4.m3u8\n")
                        .arg((index + 1) * 100000).arg(320 + index * 16).arg(180 + index * 9).arg(index).toUtf8();
                    socket->write(index == 7 ? "HTTP/1.1 404 Not Found\r\n" : "HTTP/1.1 200 OK\r\n");
                    socket->write("Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
        QTemporaryDir temporary;
        const auto path = temporary.filePath("menu.db");
        SessionRepository repository("iptv_menu_fixture", path);
        QVERIFY(repository.initialize());
        ServerConfig server {.id = "menu", .name = "Menu", .baseUrl = "test.m3u", .username = "", .serviceType = ServiceType::IPTV};
        IptvPlaylist playlist {"p", "menu", "TV", "LocalFile", "test.m3u", "test.m3u", "2026-10-13"};
        IptvChannel channel {.id = "all-routes", .name = "Channel", .groupName = "News"};
        for (int i = 0; i < 8; ++i)
            channel.streamUrls << QString("http://127.0.0.1:%1/%2").arg(endpoint.serverPort()).arg(i);
        channel.streamUrl = channel.streamUrls.front();
        QVERIFY(repository.saveIptvPlaylist(server, playlist, {channel}));
        AppViewModel vm(nullptr, path);
        vm.backToServices();
        QTRY_COMPARE(vm.services()->count(), 1);
        vm.selectServiceCard(0);
        QTRY_COMPARE(vm.currentView(), QString("iptv"));
        vm.playIptvChannel(0);
        vm.reportIptvPlaybackInfo(vm.currentIptvChannelId(), "320x180", "h264", "100000");
        const auto playing = vm.currentPlaybackUrl();
        vm.setIptvStreamMenuVisible(true);
        auto finished = [&] {
            const auto rows = vm.iptvPlaybackStreams();
            return rows.size() == 8 && rows[6].toMap().value("detail").toString().contains("416×234")
                && rows[7].toMap().value("failed").toBool();
        };
        QTRY_VERIFY_WITH_TIMEOUT(finished(), 12000);
        QCOMPARE(vm.currentPlaybackUrl(), playing);
        for (const auto& row : vm.iptvPlaybackStreams()) {
            const auto detail = row.toMap().value("detail").toString();
            QVERIFY(!detail.contains("未知"));
            QVERIFY(!detail.contains("unknown", Qt::CaseInsensitive));
        }
        const auto previousRequests = requests;
        vm.setIptvStreamMenuVisible(false);
        vm.setIptvStreamMenuVisible(true);
        QTest::qWait(300);
        QCOMPARE(requests, previousRequests);
        vm.setIptvStreamMenuVisible(false);
        vm.setIptvStreamPreference("quality");
        vm.playIptvChannel(0);
        QVERIFY(vm.currentPlaybackUrl().path().endsWith("video6.m3u8"));
        vm.closePlayerToDetails();
    }

    void playerVolumePersists()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("volume.db");
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "vibePlayerQT", "vibePlayerQT");
        settings.setFallbacksEnabled(false);
        settings.remove("playback/volume");
        const auto cliVolume = settings.value("player/volume");
        {
            AppViewModel vm(nullptr, path);
            QCOMPARE(vm.playerVolume(), 100);
            QSignalSpy changed(&vm, &AppViewModel::playerVolumeChanged);
            vm.setPlayerVolume(37);
            vm.setPlayerVolume(37);
            QCOMPARE(changed.count(), 1);
        }
        {
            AppViewModel vm(nullptr, path);
            QCOMPARE(vm.playerVolume(), 37);
            vm.setPlayerVolume(-5);
            QCOMPARE(vm.playerVolume(), 0);
        }
        {
            AppViewModel vm(nullptr, path);
            QCOMPARE(vm.playerVolume(), 0);
            vm.setPlayerVolume(120);
            QCOMPARE(vm.playerVolume(), 100);
        }
        QCOMPARE(settings.value("player/volume"), cliVolume);
        settings.remove("playback/volume");
    }

    void nativePictureInPicture()
    {
        if (QGuiApplication::platformName() == "offscreen") QSKIP("Requires a native desktop");
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("Requires FFmpeg for the temporary video");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto video = temporary.filePath("pip.mp4");
        QProcess generator;
        generator.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "testsrc2=size=480x270:rate=25",
            "-f", "lavfi", "-i", "anullsrc", "-map", "0:v", "-map", "1:a", "-map", "1:a",
            "-t", "30", "-c:v", "libx264", "-preset", "ultrafast", "-c:a", "aac", "-movflags", "+faststart", video});
        QVERIFY(generator.waitForFinished(15000));
        QCOMPARE(generator.exitCode(), 0);
        QFile subtitles(temporary.filePath("external.srt"));
        QVERIFY(subtitles.open(QIODevice::WriteOnly));
        subtitles.write("1\n00:00:00,000 --> 00:00:29,000\nPicture in picture\n");
        subtitles.close();

        AppViewModel vm(nullptr, temporary.filePath("session.db"));
        vm.setPlayerVolume(37);
        QTest::failOnWarning(QRegularExpression(".*Binding loop.*volume.*", QRegularExpression::CaseInsensitiveOption));
        vm.setAutomaticUpdateCheck(false);
        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto* player = window->findChild<MpvVideoItem*>();
        auto* pip = window->findChild<QQuickWindow*>("pictureInPicture");
        QVERIFY(player && pip);
        if (!player->pictureInPictureSupported()) QSKIP("Requires native embedding support");
#ifdef Q_OS_MACOS
        const auto stopBeforeEngineDestruction = qScopeGuard([player] { player->stop(); });
        QSignalSpy transitions(&appearance, &WindowAppearanceController::macWindowTransitionFinished);
        const auto settled = [&transitions](QWindow::Visibility visibility) {
            return !transitions.isEmpty() && transitions.last().first().toInt() == visibility;
        };
#endif
#ifdef Q_OS_WIN
        tray.attachWindowsMenu(vm);
        tray.attachPlayback(vm, *player);
        auto* menu = tray.findChild<QSystemTrayIcon*>()->contextMenu();
        auto* trayTitle = menu->findChild<QLabel*>("trayTitle");
        QVERIFY(trayTitle);
#endif
        QCOMPARE(player->volume(), 37);
        vm.openLocalPlaybackForVerification(QUrl::fromLocalFile(video));
        QTRY_VERIFY(player->position() > 0.2);
        QCOMPARE(player->volume(), 37);
        player->setVolume(23);
        QCOMPARE(vm.playerVolume(), 23);
        player->pause();
        QTRY_VERIFY(player->paused());
        player->setSpeed(1.25);
        QTRY_COMPARE(player->audioTracks()->count(), 2);
        player->selectAudioTrack(1);
        player->loadExternalSubtitle(QUrl::fromLocalFile(subtitles.fileName()));
        QTRY_COMPARE(player->subtitleTracks()->count(), 1);
        player->selectSubtitleTrack(0);
        QTRY_VERIFY(player->subtitleTracks()->trackAt(0)->selected);
        QTRY_VERIFY(player->audioTracks()->trackAt(1)->selected);
        const auto position = player->position();
#ifdef Q_OS_WIN
        const auto mainHwnd = reinterpret_cast<HWND>(window->winId());
        const auto host = FindWindowExW(mainHwnd, nullptr, L"VibePlayerMpvHostWindow", nullptr);
        QVERIFY(host);
#endif
        QSignalSpy ended(player, &MpvVideoItem::playbackEnded);
        QSignalSpy sourceChanged(player, &MpvVideoItem::sourceChanged);
        for (const auto traditional : {false, true}) {
            vm.setPlayerLayout(traditional ? "traditional" : "trendy");
            if (traditional) {
                QVERIFY(QMetaObject::invokeMethod(window, "enterPlayerFullscreen"));
                QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
#ifdef Q_OS_MACOS
                QTRY_VERIFY(settled(QWindow::FullScreen));
#endif
            }
            const auto previousVisibility = window->visibility();
            auto* button = window->findChild<QQuickItem*>(traditional ? "traditionalMiniPlayerButton" : "miniPlayerButton");
            QVERIFY(button && button->isVisible());
            QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
            QTRY_VERIFY(pip->isVisible());
            QTRY_COMPARE(window->visibility(), QWindow::Minimized);
#ifdef Q_OS_MACOS
            QTRY_VERIFY(settled(QWindow::Minimized));
#endif
#ifdef Q_OS_WIN
            QCOMPARE(trayTitle->text(), vm.selectedItemName());
#endif
            auto* overlay = pip->findChild<QQuickWindow*>("pictureInPictureOverlay");
            QVERIFY(overlay);
            QTRY_VERIFY(overlay->isExposed());
            QTRY_VERIFY(overlay->activeFocusItem());
            QTRY_COMPARE(overlay->geometry(), pip->geometry());
#ifdef Q_OS_MACOS
            QTRY_VERIFY(macOverlayAttachedAbove(pip, overlay));
#endif
            const auto previousGeometry = pip->geometry();
            QVERIFY(window->screen()->availableGeometry().contains(previousGeometry));
            const QPoint dragStart(45, 70);
            QTest::mousePress(overlay, Qt::LeftButton, {}, dragStart);
            QTest::mouseMove(overlay, dragStart - QPoint(20, 20));
            QTRY_VERIFY(pip->position() != previousGeometry.topLeft());
            QTest::mouseRelease(overlay, Qt::LeftButton, {}, dragStart);
            QTRY_COMPARE(overlay->geometry(), pip->geometry());
            QTest::mousePress(overlay, Qt::LeftButton, {}, QPoint(5, 5));
            QTest::mouseMove(overlay, QPoint(45, 25));
            QTRY_VERIFY(pip->width() < previousGeometry.width());
            QTest::mouseRelease(overlay, Qt::LeftButton, {}, QPoint(5, 5));
            QTRY_COMPARE(overlay->geometry(), pip->geometry());
            const auto shrunkWidth = pip->width();
            const QPoint rightEdge(overlay->width() - 3, overlay->height() / 2);
            QTest::mousePress(overlay, Qt::LeftButton, {}, rightEdge);
            QTest::mouseMove(overlay, rightEdge + QPoint(80, 0));
            QTRY_VERIFY(pip->width() > shrunkWidth + 40);
            QTest::mouseRelease(overlay, Qt::LeftButton, {}, rightEdge + QPoint(80, 0));
            QTRY_COMPARE(overlay->geometry(), pip->geometry());
            QTest::mouseClick(overlay, Qt::LeftButton, {}, QPoint(25, 24));
            QTRY_COMPARE(pip->flags().testFlag(Qt::WindowStaysOnTopHint), traditional);
#ifdef Q_OS_MACOS
            QTRY_VERIFY(macOverlayAttachedAbove(pip, overlay));
#endif
#ifdef Q_OS_WIN
            QCOMPARE(GetParent(host), reinterpret_cast<HWND>(pip->winId()));
            QVERIFY(IsWindowVisible(host));
#endif
            QCOMPARE(player->paused(), true);
            QCOMPARE(player->position(), position);
            QCOMPARE(player->speed(), 1.25);
            QCOMPARE(player->volume(), 23);
            QVERIFY(player->audioTracks()->trackAt(1)->selected);
            QVERIFY(player->subtitleTracks()->trackAt(0)->selected);
            if (traditional) {
                QTest::mouseDClick(overlay, Qt::LeftButton, {}, QPoint(32, 80));
            } else {
                QTest::keyClick(overlay, Qt::Key_Escape);
            }
            QTRY_VERIFY(!pip->isVisible() && window->visibility() != QWindow::Minimized);
            QTRY_COMPARE(window->visibility(), previousVisibility);
#ifdef Q_OS_MACOS
            QTRY_VERIFY(settled(previousVisibility));
#endif
#ifdef Q_OS_WIN
            QCOMPARE(GetParent(host), mainHwnd);
            QVERIFY(IsWindowVisible(host));
#endif
        }
        player->resume();
        QTRY_VERIFY(player->position() > position);
        QVERIFY(QMetaObject::invokeMethod(pip, "open"));
        const auto floatingPosition = player->position();
        QTRY_VERIFY(player->position() > floatingPosition + 0.5);
#ifdef Q_OS_MACOS
        QTRY_VERIFY(settled(QWindow::Minimized));
#endif
        window->showNormal();
        QTRY_VERIFY(!pip->isVisible());
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
#ifdef Q_OS_MACOS
        QTRY_VERIFY(settled(QWindow::FullScreen));
#endif
        QVERIFY(QMetaObject::invokeMethod(pip, "open"));
        QTRY_VERIFY(pip->isVisible());
#ifdef Q_OS_MACOS
        QTRY_VERIFY(settled(QWindow::Minimized));
#endif
        QVERIFY(ended.isEmpty());
        QVERIFY(sourceChanged.isEmpty());
        QVERIFY(!vm.hasError());
        pip->close();
        QTRY_VERIFY(vm.currentPlaybackUrl().isEmpty());
        QVERIFY(!pip->isVisible());
        QTRY_VERIFY(window->isExposed());
        // A new loadfile would open another connection even if the position
        // were restored. Exercise both a direct URL and the WebDAV proxy.
        QTcpServer origin;
        QVERIFY(origin.listen(QHostAddress::LocalHost));
        int requests = 0;
        connect(&origin, &QTcpServer::newConnection, &origin, [&] {
            auto* socket = origin.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->peek(65536).contains("\r\n\r\n")) return;
                socket->readAll();
                ++requests;
                QFile file(video);
                QVERIFY(file.open(QIODevice::ReadOnly));
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(file.size()) + "\r\n\r\n" + file.readAll());
                socket->disconnectFromHost();
            });
        });
        const QUrl direct(QString("http://127.0.0.1:%1/test.mp4").arg(origin.serverPort()));
        WebDavPlaybackProxy proxy;
        ServerConfig server;
        server.serviceType = ServiceType::WebDAV;
        server.baseUrl = direct.adjusted(QUrl::RemoveFilename).toString();
        const auto proxied = proxy.streamUrlFor(server, {}, direct);
        QVERIFY(proxied != direct);
        for (const auto& url : {direct, proxied}) {
            const auto initialRequests = requests;
            vm.openLocalPlaybackForVerification(url);
            QTRY_VERIFY(requests > initialRequests && player->position() > 0.2);
            QCOMPARE(player->volume(), url == direct ? 23 : 0);
            player->setVolume(0);
            QCOMPARE(vm.playerVolume(), 0);
            const auto before = requests;
            QVERIFY(QMetaObject::invokeMethod(pip, "open"));
            QTRY_VERIFY(pip->isVisible());
            const auto atEntry = player->position();
            QTRY_VERIFY(player->position() > atEntry + 0.6);
            QVERIFY(QMetaObject::invokeMethod(pip, "restore"));
            QTRY_VERIFY(player->position() > atEntry + 1.0);
            QCOMPARE(requests, before);
            vm.closePlayerToDetails();
        }
#ifdef Q_OS_WIN
        // Verify Windows PiP handoff when playback starts on Vulkan (winvk):
        // entering PiP must switch the file off Vulkan before SetParent, keep
        // playback advancing without errors, and restore cleanly.
        vm.setPreferVulkanVideoOutput(true);
        vm.openLocalPlaybackForVerification(QUrl::fromLocalFile(video));
        QTRY_VERIFY(player->position() > 0.2);
        const auto vulkanHost = FindWindowExW(mainHwnd, nullptr, L"VibePlayerMpvHostWindow", nullptr);
        QVERIFY(vulkanHost);
        QVERIFY(QMetaObject::invokeMethod(pip, "open"));
        QTRY_VERIFY(pip->isVisible());
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        QCOMPARE(GetParent(vulkanHost), reinterpret_cast<HWND>(pip->winId()));
        QVERIFY(IsWindowVisible(vulkanHost));
        const auto vulkanPipEntry = player->position();
        QTRY_VERIFY(player->position() > vulkanPipEntry + 0.6);
        QVERIFY(QMetaObject::invokeMethod(pip, "restore"));
        QTRY_VERIFY(!pip->isVisible() && window->visibility() != QWindow::Minimized);
        QCOMPARE(GetParent(vulkanHost), mainHwnd);
        QTRY_VERIFY(player->position() > vulkanPipEntry + 1.0);
        QVERIFY(!vm.hasError());
        vm.closePlayerToDetails();
        vm.setPreferVulkanVideoOutput(false);
#endif
#ifdef Q_OS_MACOS
        vm.openLocalPlaybackForVerification(QUrl::fromLocalFile(video));
        QTRY_VERIFY(player->position() > 0.2 && player->duration() > 0);
        QVERIFY(QMetaObject::invokeMethod(pip, "open"));
        QTRY_VERIFY(pip->isExposed());
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        QSignalSpy stopped(player, &MpvVideoItem::playbackStopped);
        QTimer::singleShot(100, qApp, [] { QCoreApplication::exit(0); });
        QCOMPARE(QCoreApplication::exec(), 0);
        QCOMPARE(stopped.size(), 1);
        QCOMPARE(player->duration(), 0.0);
        player->play();
        QCOMPARE(player->duration(), 0.0);
#endif
    }

    void nativeIptvPlaybackThenImport()
    {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows") QSKIP("Requires native Windows desktop");
        QTest::failOnWarning(QRegularExpression(".*Thread failed to finish.*"));
        QTest::failOnWarning(QRegularExpression(".*ReferenceError.*"));
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("Requires FFmpeg for the temporary local stream");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto video = temporary.filePath("iptv.mp4");
        QProcess generator;
        generator.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=25",
            "-t", "10", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-y", video});
        QVERIFY(generator.waitForFinished(15000));
        QCOMPARE(generator.exitCode(), 0);
        const auto backupVideo = temporary.filePath("backup.mp4");
        QVERIFY(QFile::copy(video, backupVideo));
        QFile playlist(temporary.filePath("channels.m3u"));
        QVERIFY(playlist.open(QIODevice::WriteOnly));
        playlist.write("#EXTM3U\n");
        for (int i = 0; i < 100; ++i) {
            if (i == 0) {
                playlist.write(QString("#EXTINF:-1 group-title=\"Local\",Channel 0\n%1\n")
                    .arg(QUrl::fromLocalFile(temporary.filePath("missing-hd.mp4")).toString()).toUtf8());
            }
            playlist.write(QString("#EXTINF:-1 group-title=\"Local\",Channel %1\n%2\n")
                .arg(i).arg(QUrl::fromLocalFile(video).toString()).toUtf8());
            if (i == 0) {
                playlist.write(QString("#EXTINF:-1 group-title=\"Local\",Channel 0\n%1\n")
                    .arg(QUrl::fromLocalFile(backupVideo).toString()).toUtf8());
                for (int route = 0; route < 4; ++route) {
                    playlist.write(QString("#EXTINF:-1 group-title=\"Local\",Channel 0\n%1\n")
                        .arg(QUrl::fromLocalFile(temporary.filePath(QString("missing-%1.mp4").arg(route))).toString()).toUtf8());
                }
            }
        }
        playlist.close();
        AppViewModel vm(nullptr, temporary.filePath("session.db"));
        vm.setAutomaticUpdateCheck(false);
        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        QElapsedTimer elapsed;
        elapsed.start();
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        qInfo() << "Native IPTV loaded:" << elapsed.elapsed();
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* root = engine.rootObjects().first();
        auto* window = qobject_cast<QQuickWindow*>(root);
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        vm.setServiceType("IPTV");
        vm.setServerName("Native IPTV test");
        vm.setIptvFilePath(playlist.fileName());
        vm.saveServiceCard();
        QTRY_COMPARE(vm.services()->count(), 1);
        {
            SessionRepository fixture("native-iptv-quality", temporary.filePath("session.db"));
            const auto serviceId = vm.services()->cardAt(0)->server.id;
            const auto channels = fixture.loadIptvChannels(serviceId);
            QVERIFY(channels && !channels->empty());
            const auto& channel = channels->front();
            QCOMPARE(channel.streamUrls.size(), 7);
            const auto now = QDateTime::currentDateTimeUtc();
            std::vector<IptvStreamInfo> infos {
                {.url = channel.streamUrls[0], .available = true, .width = 1920, .height = 1080, .checkedAt = now},
                {.url = channel.streamUrls[1], .available = true, .width = 1280, .height = 720, .checkedAt = now},
                {.url = channel.streamUrls[2], .available = true, .width = 640, .height = 360, .checkedAt = now}};
            QVERIFY(fixture.updateIptvChannelProbe(channel.playlistId, channel.id, 1920, 1080, 0, "h264", "available", infos));
        }
        qInfo() << "Native IPTV imported:" << elapsed.elapsed();
        vm.selectServiceCard(0);
        QTRY_COMPARE(vm.currentView(), QString("iptv"));
        QCOMPARE(vm.iptvChannels()->count(), 100);
        vm.playIptvChannel(0);
        QTRY_COMPARE(vm.currentView(), QString("player"));
        auto* player = root->findChild<MpvVideoItem*>();
        QVERIFY(player);
        QTRY_VERIFY(player->liveStream());
        QTRY_VERIFY(player->position() > 0.1);
        QCOMPARE(vm.currentPlaybackUrl(), QUrl::fromLocalFile(video)); // Failed HD fell back to SD.
        QVERIFY(!vm.hasError());
        QTRY_COMPARE(vm.iptvChannels()->channelAt(0)->width, 1280);
        QTRY_COMPARE(vm.iptvChannels()->channelAt(0)->height, 720);
        auto* streamButton = root->findChild<QQuickItem*>("iptvStreamButton");
        QVERIFY(streamButton);
        QVERIFY(streamButton->isVisible());
        QVERIFY(QMetaObject::invokeMethod(streamButton, "clicked"));
        auto* streamMenu = root->findChild<QQuickItem*>("iptvStreamMenu");
        QVERIFY(streamMenu);
        QTRY_VERIFY(streamMenu->window() && streamMenu->window()->isVisible());
        QCOMPARE(streamMenu->property("count").toInt(), 7);
        // Tool windows must not overlap: repeatedly raising the controls under
        // the translucent menu exposes the progress bar through its lower rows.
        const auto menuAboveControls = [](QQuickItem* menu, QQuickItem* button) {
            return menu->window()->y() + menu->window()->height() <= button->window()->y() - 10;
        };
        QTRY_VERIFY(menuAboveControls(streamMenu, streamButton));
        const auto originalWindowSize = window->size();
        window->resize(980, 640);
        // QWindow applies native resize events asynchronously. Wait for the
        // capped menu size before measuring hover stability.
        QTRY_VERIFY(streamMenu->window()->height() < 440);
        QTRY_VERIFY(menuAboveControls(streamMenu, streamButton));
        QQmlExpression menuWithinPlayer(qmlContext(streamMenu), streamMenu,
            "playerTrackMenuWindow.y >= playerPage.mapToGlobal(0, 0).y + 12");
        QTRY_VERIFY(menuWithinPlayer.evaluate().toBool());
        QTRY_VERIFY(streamMenu->property("contentHeight").toReal() > streamMenu->height());
        QQmlExpression menuFullyOpen(qmlContext(streamMenu), streamMenu,
            "playerTrackMenuRoot.revealProgress === 1");
        QTRY_VERIFY(menuFullyOpen.evaluate().toBool());
        // Hovering the lower rows must leave both native surfaces in place.
        const auto menuGeometry = streamMenu->window()->geometry();
        for (int move = 0; move < 5; ++move) {
            QTest::mouseMove(streamMenu->window(), QPoint(25 + move * 10, streamMenu->window()->height() - 25));
        }
        QCOMPARE(streamMenu->window()->geometry(), menuGeometry);
        // Changing layout while the menu is open must also update its bounds.
        vm.setPlayerLayout("traditional");
        auto* traditionalStreamButton = root->findChild<QQuickItem*>("traditionalIptvStreamButton");
        QVERIFY(traditionalStreamButton);
        QTRY_VERIFY(traditionalStreamButton->isVisible());
        QTRY_VERIFY(menuAboveControls(streamMenu, traditionalStreamButton));
        vm.setPlayerLayout("trendy");
        QTRY_VERIFY(menuAboveControls(streamMenu, streamButton));
        window->resize(originalWindowSize);
        QTRY_COMPARE(streamMenu->window()->height(), 440);
        QTRY_VERIFY(menuAboveControls(streamMenu, streamButton));
        const auto streams = vm.iptvPlaybackStreams();
        const auto backupId = streams[2].toMap().value("id").toString();
        QQmlExpression menuReady(qmlContext(streamMenu), streamMenu, "itemAtIndex(2) !== null");
        QTRY_VERIFY(menuReady.evaluate().toBool());
        QQmlExpression selectBackup(qmlContext(streamMenu), streamMenu,
            "itemAtIndex(2).clicked()");
        selectBackup.evaluate();
        QVERIFY2(!selectBackup.hasError(), qPrintable(selectBackup.error().toString()));
        QTRY_COMPARE(vm.currentPlaybackUrl(), QUrl::fromLocalFile(backupVideo));
        QTRY_VERIFY(player->position() > 0.1);
        QVERIFY(!vm.hasError());
        bool backupSelected = false;
        for (const auto& row : vm.iptvPlaybackStreams()) {
            const auto item = row.toMap();
            if (item.value("id").toString() == backupId) backupSelected = item.value("current").toBool();
        }
        QVERIFY(backupSelected);
        QString primaryId;
        for (const auto& row : streams) {
            const auto item = row.toMap();
            if (item.value("current").toBool()) primaryId = item.value("id").toString();
        }
        QVERIFY(!primaryId.isEmpty());
        vm.switchIptvPlaybackStream(primaryId);
        vm.switchIptvPlaybackStream(backupId); // Old queued file events cannot fail the latest route.
        QTRY_COMPARE(vm.currentPlaybackUrl(), QUrl::fromLocalFile(backupVideo));
        QTRY_VERIFY(player->position() > 0.1);
        QTest::qWait(100);
        QVERIFY(!vm.hasError());
        vm.setPlayerLayout("traditional");
        QTRY_VERIFY(traditionalStreamButton->isVisible());
        QVERIFY(QMetaObject::invokeMethod(traditionalStreamButton, "clicked"));
        QTRY_VERIFY(streamMenu->window() && streamMenu->window()->isVisible());
        QTRY_VERIFY(menuAboveControls(streamMenu, traditionalStreamButton));
        QQmlExpression closeStreams(qmlContext(streamMenu), streamMenu, "playerPage.closeTrackMenu()");
        closeStreams.evaluate();
        QVERIFY2(!closeStreams.hasError(), qPrintable(closeStreams.error().toString()));
        vm.setPlayerLayout("trendy");
        qInfo() << "Native IPTV playing:" << elapsed.elapsed();
        QTest::qWait(2000);
        vm.closePlayerToDetails();
        vm.backToServices();
        qInfo() << "Native IPTV left playback:" << elapsed.elapsed();
        QTest::qWait(500);
        vm.beginAddServiceCard();
        vm.setServiceType("IPTV");
        QQmlExpression showForm(qmlContext(root), root, "serviceDialog.open()");
        showForm.evaluate();
        QVERIFY2(!showForm.hasError(), qPrintable(showForm.error().toString()));
        QTest::qWait(250);
        QQmlExpression header(qmlContext(root), root, "windowHeader");
        QQmlExpression page(qmlContext(root), root, "mainPageRoot");
        const auto headerItem = header.evaluate().value<QObject*>();
        const auto pageItem = page.evaluate().value<QObject*>();
        QVERIFY(headerItem && pageItem);
        const auto backdropSources = [&]() {
            QList<QQuickItem*> sources;
            QList<QQuickItem*> pending{window->contentItem()};
            while (!pending.isEmpty()) {
                auto* item = pending.takeLast();
                pending.append(item->childItems());
                if (!item->inherits("QQuickShaderEffectSource")) continue;
                const auto source = item->property("sourceItem").value<QObject*>();
                if (source == headerItem || source == pageItem) sources.append(item);
            }
            return sources;
        };
        QTRY_COMPARE(backdropSources().size(), 2);
        for (auto* item : backdropSources()) QCOMPARE(item->window(), window);
        vm.chooseIptvPlaylistFile();
        QTest::qWait(800);
        QFileDialog* picker = nullptr;
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (widget->objectName() == "fileSelectionDialog" && widget->isVisible())
                picker = qobject_cast<QFileDialog*>(widget);
        }
        QVERIFY2(picker, "IPTV picker rejected itself after playback and service form opening");
        QTRY_VERIFY(nativeFileDialogVisible(picker->windowTitle()));
        picker->reject();
        QQmlExpression hideForm(qmlContext(root), root, "serviceDialog.close()");
        hideForm.evaluate();
        window->hide();
        QTest::qWait(1200); // Let the native Shell and its deferred helper cleanup finish.
        qInfo() << "Native IPTV workflow milliseconds:" << elapsed.elapsed();
#else
        QSKIP("Windows native IPTV and file picker integration");
#endif
    }
    void navidromeLyricsTiming()
    {
        const auto parse = [](const QJsonArray& tracks) {
            return NavidromeLyrics::fromResponse({{"lyricsList", QJsonObject{{"structuredLyrics", tracks}}}});
        };
        QVERIFY(parse({}).lines().isEmpty());
        const QJsonObject plain{{"synced", false}, {"line", QJsonArray{QJsonObject{{"value","Full text"}}}}};
        QCOMPARE(parse({plain}).lineAt(10), -1);
        QCOMPARE(parse({plain}).timeAt(0), -1.0);
        auto multiline = plain;
        multiline["line"] = QJsonArray{QJsonObject{{"value","First\r\nSecond"}}};
        QCOMPARE(parse({multiline}).lines(), QStringList({"First","Second"}));
        QJsonObject timed{{"synced",true}, {"offset",100}, {"line",QJsonArray{
            QJsonObject{{"start",500},{"value","星 & 月"}},
            QJsonObject{{"start",1800},{"value","Dawn"}},
            QJsonObject{{"start",1800},{"value","晨光"}}}}};
        const QJsonArray cues{
            QJsonObject{{"start",500},{"value","星"},{"byteStart",0},{"byteEnd",2}},
            QJsonObject{{"start",900},{"value","月"},{"byteStart",6},{"byteEnd",8}}};
        timed["cueLine"] = QJsonArray{QJsonObject{{"index",0},{"value","星 & 月"},{"cue",cues}}};
        const auto lyrics = parse({plain, timed});
        QCOMPARE(lyrics.lines(), QStringList({"星 & 月","Dawn\n晨光"}));
        QCOMPARE(lyrics.lineAt(0.399), -1);
        QCOMPARE(lyrics.lineAt(0.4), 0);
        QCOMPARE(lyrics.sungLength(0, 0.4), 1);
        QCOMPARE(lyrics.sungLength(0, 0.8), 5);
        QCOMPARE(lyrics.sungLength(1, 2), -1);
        QCOMPARE(lyrics.lineAt(1.7), 1);
        QCOMPARE(lyrics.timeAt(1), 1.7);
        QCOMPARE(lyrics.lineAt(1.2), 0);
        timed["offset"] = -200;
        QCOMPARE(parse({timed}).timeAt(0), 0.7);
        timed["cueLine"] = QJsonArray{QJsonObject{{"index",0},{"value","星 & 月"},
            {"cue",QJsonArray{QJsonObject{{"start",500},{"value","星"},{"byteStart",0},{"byteEnd",9000}}}}}};
        QCOMPARE(parse({timed}).sungLength(0, 1), -1);
        auto malformed = timed;
        malformed["line"] = QJsonArray{QJsonObject{{"start",100},{"value","A"}},QJsonObject{{"value","B"}}};
        QVERIFY(!parse({malformed}).timed());
        timed["kind"] = "translation";
        QCOMPARE(parse({timed, plain}).lines(), QStringList{"Full text"});
    }

    void navidromeLibraryAndPlayback()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QSet<QString> salts;
        QStringList streams;
        QString search;
        bool starred = false;
        bool rejectLogin = false;
        bool validAuth = true;
        int artworkRequests = 0;
        QStringList lyricsRequests;
        QList<QUrlQuery> playlistWrites;
        QJsonObject playlist{{"id","p1"},{"name","Mix"},{"owner","user+test"},{"readonly",false}};
        const QJsonObject smart{{"id","p2"},{"name","Smart"},{"owner","user+test"},{"readonly",true}};
        const QJsonObject shared{{"id","p3"},{"name","Shared"},{"owner","other"},{"public",true}};
        bool denyWrite = false;
        bool deleted = false;
        const QString password = "test+pass";
        const QJsonObject album{{"id","a1"},{"name","Sunset City"},{"artist","The Satellites"},
                                {"year",2026},{"songCount",2},{"coverArt","al-1"},{"genre","Indie Pop"}};
        const QJsonArray songs{
            QJsonObject{{"id","s1"},{"title","After Hours"},{"album","Sunset City"},{"artist","The Satellites"},{"duration",207}},
            QJsonObject{{"id","s2"},{"title","Midnight Train"},{"album","[Unknown Album]"},{"artist","The Satellites"},{"duration",168},{"coverArt","al-5"}}};
        QJsonArray entries = songs;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            while (auto* socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                    const auto bytes = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", bytes);
                    const auto end = bytes.indexOf("\r\n\r\n");
                    if (end < 0 || socket->property("handled").toBool()) return;
                    qint64 length = 0;
                    for (const auto& line : bytes.first(end).split('\n'))
                        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toLongLong();
                    if (bytes.size() < end + 4 + length) return;
                    socket->setProperty("handled", true);
                    const auto url = QUrl::fromEncoded(bytes.first(end).split(' ').value(1));
                    QUrlQuery query(url);
                    if (bytes.startsWith("POST ")) {
                        validAuth &= !url.hasQuery() && bytes.first(end).contains("application/x-www-form-urlencoded");
                        query.setQuery(QString::fromLatin1(bytes.mid(end + 4)).replace('+', ' '));
                        playlistWrites.append(query);
                    }
                    const auto salt = query.queryItemValue("s");
                    const auto token = QCryptographicHash::hash((password + salt).toUtf8(), QCryptographicHash::Md5).toHex();
                    validAuth &= url.path().startsWith("/music/rest/") && salt.size() >= 6 && !salts.contains(salt)
                        && query.queryItemValue("u", QUrl::FullyDecoded) == "user+test" && !query.hasQueryItem("p")
                        && query.queryItemValue("t") == QString::fromLatin1(token) && query.queryItemValue("f") == "json";
                    salts.insert(salt);
                    const auto api = url.fileName().section('.', 0, 0);
                    QJsonObject data{{"status","ok"}};
                    QByteArray body, mime = "application/json";
                    if (api == "ping" && rejectLogin) {
                        data = {{"status","failed"},{"error",QJsonObject{{"code",40}}}};
                    } else if (api == "getAlbumList2") {
                        QJsonArray albums{album};
                        for (int i = 2; i <= 8; ++i) {
                            auto next = album;
                            next["id"] = QString("a%1").arg(i);
                            next["coverArt"] = QString("al-%1").arg(i);
                            next["name"] = QString("Record %1").arg(i);
                            albums.append(next);
                        }
                        data["albumList2"] = QJsonObject{{"album", albums}};
                    } else if (api == "getAlbum") {
                        auto doc = album;
                        doc["song"] = songs;
                        data["album"] = doc;
                    } else if (api == "search3") {
                        search = query.queryItemValue("query", QUrl::FullyDecoded);
                        data["searchResult3"] = QJsonObject{{"song", songs},{"album", QJsonArray{album}}};
                    } else if (api == "getArtists") {
                        QJsonArray artists;
                        for (int i = 0; i < 40; ++i)
                            artists.append(QJsonObject{{"id",QString::number(i)},{"name","The Satellites"},{"albumCount",1}});
                        data["artists"] = QJsonObject{{"index",QJsonArray{QJsonObject{{"artist",artists}}}}};
                    } else if (api == "getArtist") {
                        data["artist"] = QJsonObject{{"id",query.queryItemValue("id")},{"name","The Satellites"},{"album",QJsonArray{album}}};
                    } else if (api == "getPlaylists") {
                        auto lists = QJsonArray{smart, shared};
                        if (!deleted) lists.prepend(playlist);
                        data["playlists"] = QJsonObject{{"playlist",lists}};
                    } else if (api == "getPlaylist") {
                        auto doc = query.queryItemValue("id") == "p2" ? smart : playlist;
                        doc["entry"] = entries;
                        data["playlist"] = doc;
                    } else if (api == "createPlaylist") {
                        data["playlist"] = QJsonObject{{"id","new"},{"name",query.queryItemValue("name")}};
                    } else if (api == "updatePlaylist") {
                        validAuth &= query.queryItemValue("playlistId") == "p1";
                        if (denyWrite) {
                            data = {{"status","failed"},{"error",QJsonObject{{"code",50}}}};
                        } else if (query.hasQueryItem("name")) {
                            playlist["name"] = query.queryItemValue("name", QUrl::FullyDecoded);
                            playlist["comment"] = query.queryItemValue("comment", QUrl::FullyDecoded);
                            playlist["public"] = query.queryItemValue("public") == "true";
                        } else if (query.hasQueryItem("songIndexToRemove")) {
                            entries.removeAt(query.queryItemValue("songIndexToRemove").toInt());
                        } else {
                            for (const auto& song : query.allQueryItemValues("songIdToAdd"))
                                entries.append(songs.at(song == "s1" ? 0 : 1));
                        }
                    } else if (api == "deletePlaylist") {
                        deleted = query.queryItemValue("id") == "p1";
                    } else if (api == "getStarred2") {
                        data["starred2"] = QJsonObject{{"song",songs}};
                    } else if (api == "star" || api == "unstar") {
                        starred = api == "star" && query.queryItemValue("id") == "s1";
                    } else if (api == "getLyricsBySongId") {
                        const auto id = query.queryItemValue("id");
                        lyricsRequests.append(id);
                        validAuth &= query.queryItemValue("enhanced") == "true";
                        QJsonObject track{{"lang","eng"}, {"synced",false},
                                          {"line",QJsonArray{QJsonObject{{"value","Midnight by the river"}}}}};
                        if (id == "s1") {
                            QJsonArray rows;
                            for (const auto* line : {"At the edge of the city", "We left the last light on",
                                 "The rooftops glow", "We follow the evening", "Out past the station",
                                 "One more mile", "And all the way home", "The sky is ours",
                                 "When the moon rises", "Over quiet streets", "We start again"})
                                rows.append(QJsonObject{{"start",int(rows.size()) * 1200},{"value",line}});
                            track["line"] = rows;
                            track["synced"] = true;
                            track["cueLine"] = QJsonArray{QJsonObject{{"index",3},{"value","We follow the evening"},
                                {"cue",QJsonArray{
                                    QJsonObject{{"start",3600},{"byteStart",0},{"byteEnd",8},{"value","We follow"}},
                                    QJsonObject{{"start",4400},{"byteStart",10},{"byteEnd",20},{"value","the evening"}}}}}};
                        }
                        data["lyricsList"] = QJsonObject{{"structuredLyrics",QJsonArray{track}}};
                    } else if (api == "stream") {
                        streams.append(query.queryItemValue("id"));
                        mime = "audio/wav";
                        body = QByteArray::fromHex("5249464624a8030057415645666d74201000000001000100401f0000803e0000020010006461746100a80300");
                        body.append(QByteArray(239616, '\0'));
                    } else if (api == "getCoverArt") {
                        ++artworkRequests;
                        // Different hues across the sleeve catch regressions to a single average color.
                        const bool cool = query.queryItemValue("id") == "al-5";
                        QImage cover(512, 512, QImage::Format_RGB32);
                        QPainter painter(&cover);
                        painter.setRenderHint(QPainter::Antialiasing);
                        QLinearGradient sky(0, 325, 512, 80);
                        sky.setColorAt(0, cool ? "#2671ca" : "#f24545");
                        sky.setColorAt(0.45, cool ? "#83dcea" : "#ffac6b");
                        sky.setColorAt(1, cool ? "#374696" : "#8352a3");
                        painter.fillRect(cover.rect(), sky);
                        painter.setPen(Qt::NoPen);
                        painter.setBrush(QColor(cool ? "#eaffff" : "#fff0c3"));
                        painter.drawEllipse(QPoint(230, 225), 100, 100);
                        painter.setBrush(QColor("#70412360"));
                        painter.drawEllipse(-350, 259, 810, 450);
                        painter.setBrush(QColor("#a0301647"));
                        painter.drawEllipse(92, 247, 940, 690);
                        painter.setBrush(QColor(cool ? "#122452" : "#351b40"));
                        painter.drawEllipse(-180, 332, 740, 590);
                        painter.setBrush(QColor("#13142b"));
                        painter.drawEllipse(112, 380, 900, 580);
                        painter.end();
                        QBuffer out(&body);
                        out.open(QIODevice::WriteOnly);
                        cover.save(&out, "PNG");
                        mime = "image/png";
                    } else if (api != "ping") {
                        data = {{"status","failed"},{"error", QJsonObject{{"code",70}}}};
                    }
                    if (body.isEmpty()) body = QJsonDocument(QJsonObject{{"subsonic-response", data}}).toJson();
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: " + mime + "\r\nContent-Length: "
                        + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
        AppViewModel vm(nullptr, temporary.filePath("cards.db"));
        vm.setAutomaticUpdateCheck(false);
        suppressStartupFfmpegWarning(vm);
        vm.setPageTransitionsEnabled(false);
        vm.setLanguageMode("zh_CN");
        vm.setThemeMode("light");
        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        vm.beginAddServiceCard();
        vm.setServiceType("Navidrome");
        vm.setServerName("Studio");
        vm.setUsername("user+test");
        vm.setServerUrl(QString("http://127.0.0.1:%1/music").arg(server.serverPort()));
        vm.setPassword(password);
        vm.setAutoLogin(false);
        vm.saveServiceCard();
        auto* library = vm.navidrome();
        QTRY_COMPARE(vm.currentView(), QString("navidrome"));
        QTRY_COMPARE(library->page().value("tiles").toList().size(), 8);
        QTRY_COMPARE(vm.services()->count(), 1);
        QCOMPARE(vm.services()->cardAt(0)->server.serviceType, ServiceType::Navidrome);
        QTRY_VERIFY(artworkRequests >= 1);
        QTRY_VERIFY(!library->artwork("al-1").isEmpty());
        auto* selection = window->findChild<QQuickItem*>("musicNavSelection");
        QVERIFY(selection && selection->isVisible());
        const auto navButton = [selection](const QString& name) -> QQuickItem* {
            for (auto* item : selection->parentItem()->childItems())
                if (item->objectName() == "musicNav_" + name) return item;
            return nullptr;
        };
        auto* artists = navButton("artists");
        auto* newest = navButton("newest");
        auto* albums = navButton("albums");
        QVERIFY(artists && newest && albums);
        vm.setPageTransitionsEnabled(true);
        QSignalSpy movement(selection, &QQuickItem::yChanged);
        QVERIFY(QMetaObject::invokeMethod(artists, "clicked"));
        QTRY_COMPARE(library->page().value("section").toString(), QString("artists"));
        QTRY_COMPARE(selection->y(), artists->y());
        QVERIFY(!movement.isEmpty());
        // Switch again before the first request completes. Only the latest selection may stick.
        QVERIFY(QMetaObject::invokeMethod(albums, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(newest, "clicked"));
        QTRY_COMPARE(library->page().value("section").toString(), QString("newest"));
        QTRY_COMPARE(selection->y(), newest->y());
        vm.setPageTransitionsEnabled(false);
        auto* play = window->findChild<QQuickItem*>("navidromeHeroPlay");
        QVERIFY(play && play->isVisible());
        auto* player = window->findChild<MpvVideoItem*>();
        QVERIFY(player);
#ifdef Q_OS_MACOS
        attachMacMediaControls(*player, vm);
        tray.attachMacMenu(vm, player);
        auto* trayMenu = tray.findChild<QSystemTrayIcon*>()->contextMenu();
#elif defined(Q_OS_WIN)
        tray.attachWindowsMenu(vm);
        tray.attachPlayback(vm, *player);
        auto* trayMenu = tray.findChild<QSystemTrayIcon*>()->contextMenu();
        auto* title = trayMenu->findChild<QLabel*>("trayTitle");
        auto* artist = trayMenu->findChild<QLabel*>("trayDetail");
        auto* status = trayMenu->findChild<QLabel*>("trayStatus");
        QVERIFY(title && artist && status);
#else
        tray.attachPlayback(vm, *player);
        auto* trayMenu = tray.findChild<QSystemTrayIcon*>()->contextMenu();
        auto* header = trayMenu->findChild<QAction*>("trayNowPlaying");
        QVERIFY(header);
#endif
        QVERIFY(QMetaObject::invokeMethod(play, "clicked"));
        QTRY_COMPARE(vm.currentView(), QString("player"));
        QCOMPARE(vm.webDavAudioQueueCount(), 2);
        QCOMPARE(vm.webDavAudioCurrentName(), QString("After Hours"));
        QVERIFY(!vm.currentPlaybackUrl().hasQuery());
        QCOMPARE(vm.currentPlaybackUrl().host(), QString("127.0.0.1"));
        QTRY_VERIFY(streams.contains("s1"));
        QTRY_VERIFY(player->position() > 0);
#ifdef Q_OS_WIN
        QTRY_COMPARE(title->text(), QString("After Hours"));
        QCOMPARE(artist->text(), QString("The Satellites"));
#elif !defined(Q_OS_MACOS)
        QTRY_VERIFY(header->isVisible() && header->text().contains("After Hours"));
#endif
        auto* art = window->findChild<QQuickItem*>("audioCoverImage");
        QVERIFY(art);
        QTRY_VERIFY(art->isVisible());
        QCOMPARE(art->property("imageUrl").toString(), library->artwork("al-1"));
#ifdef Q_OS_MACOS
        QTRY_COMPARE(macNowPlayingSnapshot().value("title").toString(), QString("After Hours"));
        QTRY_VERIFY(macNowPlayingSnapshot().value("cover").toBool());
        QVERIFY(macNowPlayingSnapshot().value("next").toBool());
        QVERIFY(!macNowPlayingSnapshot().value("previous").toBool());
#endif
        auto* backdrop = window->findChild<QQuickItem*>("audioBackdrop");
        auto* toggle = window->findChild<QQuickItem*>("audioQueueToggle");
        auto* panel = window->findChild<QQuickItem*>("audioQueuePanel");
        QVERIFY(backdrop && toggle && panel && panel->isVisible());
        const auto tone = [backdrop] { return backdrop->property("leftTint").value<QColor>(); };
        QTRY_VERIFY(tone().red() > tone().blue() + 30);
        QTRY_VERIFY(backdrop->property("rightTint").value<QColor>().blue() > tone().blue());
        const auto stream = vm.currentPlaybackUrl();
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QTRY_VERIFY(!panel->isVisible());
        QCOMPARE(vm.currentPlaybackUrl(), stream);
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QTRY_VERIFY(panel->isVisible());
        auto* lyricsToggle = window->findChild<QQuickItem*>("audioLyricsToggle");
        auto* lines = window->findChild<QQuickItem*>("audioLyricsList");
        QVERIFY(lyricsToggle && lyricsToggle->isVisible() && lines);
        QVERIFY(lyricsRequests.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(lyricsToggle, "clicked"));
        QTRY_COMPARE(library->lyricsState(), QString("timed"));
        QTRY_VERIFY(lines->isVisible() && !panel->isVisible());
        QTRY_COMPARE(lines->property("count").toInt(), 11);
        QTRY_VERIFY(lines->property("currentIndex").toInt() >= 1);
        player->togglePause();
        QTRY_VERIFY(player->paused());
#ifdef Q_OS_WIN
        QTRY_VERIFY(status->text().contains(vm.trText("tray.paused")));
#endif
        player->seekAbsolute(1.5);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 1);
        auto* follow = window->findChild<QQuickItem*>("audioLyricsFollow");
        QVERIFY(follow);
        const auto aligned = [lines] {
            auto* row = lines->property("currentItem").value<QQuickItem*>();
            return row && std::abs(row->mapToItem(lines, QPointF{}).y() - lines->property("focusY").toReal()) < 2;
        };
        QTRY_VERIFY(aligned());
        QTRY_VERIFY(!lines->property("moving").toBool());
        const auto scrollY = [lines] { return lines->property("contentY").toReal(); };
        // Give each event a distinct timestamp, as a real mouse would.
        quint64 timestamp = 1000;
        const auto wheel = [&](int delta) {
            const auto pos = lines->mapToScene(lines->boundingRect().center());
            QWheelEvent event(pos, window->mapToGlobal(pos.toPoint()), {}, QPoint(0, delta),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            event.setTimestamp(timestamp += 400);
            QCoreApplication::sendEvent(window, &event);
            QVERIFY(event.isAccepted());
            QTRY_VERIFY(follow->isVisible());
            QTRY_VERIFY(!lines->property("moving").toBool());
            QCOMPARE(lines->property("currentIndex").toInt(), -1);
        };
        // A transient offset during the flick is insufficient: ApplyRange used
        // to snap back at the end of every wheel step, in both directions.
        const auto initialY = scrollY();
        wheel(-240);
        const auto downY = scrollY();
        QVERIFY(downY > initialY);
        wheel(120);
        QVERIFY(scrollY() < downY);
        QVERIFY(QMetaObject::invokeMethod(follow, "clicked"));
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 1);
        QTRY_VERIFY(aligned());
        QTRY_VERIFY(!lines->property("moving").toBool());
        vm.setPageTransitionsEnabled(true);
        wheel(-240);
        QVERIFY(scrollY() > initialY);
        QTRY_COMPARE_WITH_TIMEOUT(lines->property("currentIndex").toInt(), 1, 7000);
        QTRY_VERIFY(aligned());
        QVERIFY(player->paused());
        vm.setPageTransitionsEnabled(false);
        wheel(-120);
        QQmlExpression lineReady(qmlContext(lines), lines, "itemAtIndex(3) !== null");
        QTRY_VERIFY(lineReady.evaluate().toBool());
        QQmlExpression clickLine(qmlContext(lines), lines, "itemAtIndex(3).clicked()");
        clickLine.evaluate();
        QVERIFY2(!clickLine.hasError(), qPrintable(clickLine.error().toString()));
        QTRY_VERIFY(std::abs(player->position() - 3.6) < 0.2);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 3);
        QCOMPARE(vm.currentPlaybackUrl(), stream);
        QVERIFY(player->paused());
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
        QTRY_VERIFY(panel->isVisible() && !lines->isVisible());
        QVERIFY(QMetaObject::invokeMethod(lyricsToggle, "clicked"));
        QTRY_VERIFY(lines->isVisible());
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 3);
        player->seekAbsolute(0.25);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 0);
        QCOMPARE(lyricsRequests, QStringList{"s1"});
        auto* motion = window->findChild<QQuickItem*>("audioPlayerTransition");
        auto* coverFrame = window->findChild<QQuickItem*>("audioCoverFrame");
        QVERIFY(motion && coverFrame);
        QSignalSpy sourceChanges(player, &MpvVideoItem::sourceChanged);
        vm.setPageTransitionsEnabled(true);
        vm.minimizeWebDavAudioPlayer();
        QCOMPARE(vm.currentView(), QString("navidrome"));
        auto* mini = window->findChild<QQuickItem*>("miniPlayerSurface");
        auto* open = window->findChild<QQuickItem*>("miniPlayerOpen");
        QVERIFY(mini && mini->isVisible() && open);
        QVERIFY(motion->isVisible());
        QTRY_VERIFY(!motion->isVisible());
        QCOMPARE(motion->property("expansion").toReal(), 0.0);
        QVERIFY(!coverFrame->isVisible());
        QCOMPARE(sourceChanges.count(), 0);
        QVERIFY(player->paused());
        vm.setPageTransitionsEnabled(false);
        const auto miniTone = [mini] { return mini->property("sleeveTone").value<QColor>(); };
        QTRY_VERIFY(miniTone().red() > miniTone().blue() + 15);
        QCOMPARE(vm.currentPlaybackUrl(), stream);
        const auto originalQueue = library->queue();
        auto* picker = window->findChild<QObject*>("playlistDialog");
        auto* miniAdd = window->findChild<QQuickItem*>("miniPlayerAddSong");
        QVERIFY(picker && miniAdd && miniAdd->isVisible());
        QVERIFY(QMetaObject::invokeMethod(miniAdd, "clicked"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QTRY_COMPARE(library->playlistChoices("").size(), 3);
        QCOMPARE(library->playlistChoices(" miX ").size(), 1);
        QVERIFY(!library->playlistChoices("Smart").first().toMap().value("editable").toBool());
        QVERIFY(!library->playlistChoices("Shared").first().toMap().value("editable").toBool());
        library->addToPlaylist("p2");
        QCOMPARE(picker->property("errorKey").toString(), QString("forbidden"));
        QVERIFY(playlistWrites.isEmpty());
        library->addToPlaylist("p1");
        library->addToPlaylist("p1");
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(playlistWrites.size(), 1);
        QCOMPARE(playlistWrites.last().allQueryItemValues("songIdToAdd"), QStringList{"s1"});
        QCOMPARE(library->queue(), originalQueue);
        QCOMPARE(vm.currentPlaybackUrl(), stream);
        QCOMPARE(sourceChanges.count(), 0);
        QVERIFY(player->paused());
        auto* submit = picker->findChild<QQuickItem*>("playlistSubmit");
        auto* name = picker->findChild<QQuickItem*>("playlistName");
        QVERIFY(submit && name);
        const auto songAction = [window](const QString& buttonName) -> QQuickItem* {
            QList<QQuickItem*> pending{window->contentItem()};
            while (!pending.isEmpty()) {
                auto* item = pending.takeLast();
                if (item->objectName() == buttonName && item->isVisible()) return item;
                pending.append(item->childItems());
            }
            return nullptr;
        };
        auto* addSong = songAction("playlistAddSong_0");
        auto* addAlbum = songAction("playlistAddAlbum");
        QVERIFY(addSong && addAlbum);
        QVERIFY(QMetaObject::invokeMethod(addSong, "clicked"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QCOMPARE(library->pendingSongCount(), 1);
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(!addSong->property("confirmed").toBool());
        vm.setPageTransitionsEnabled(true);
        QVERIFY(QMetaObject::invokeMethod(addAlbum, "clicked"));
        QTRY_VERIFY(!library->playlistLoading());
        QVERIFY(QMetaObject::invokeMethod(submit, "clicked"));
        const QString mixName = "夜 + 雨 & 100%";
        name->setProperty("text", mixName);
        QVERIFY(QMetaObject::invokeMethod(submit, "clicked"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(playlistWrites.size(), 2);
        QCOMPARE(playlistWrites.last().queryItemValue("name", QUrl::FullyDecoded), mixName);
        QCOMPARE(playlistWrites.last().allQueryItemValues("songId"), QStringList({"s1","s2"}));
        QVERIFY(!playlistWrites.last().hasQueryItem("playlistId"));
        QVERIFY(addAlbum->property("confirmed").toBool());
        QVERIFY(!addSong->property("confirmed").toBool());
        auto* favorite = songAction("favoriteSong_0");
        QVERIFY(favorite);
        QCOMPARE(favorite->property("glyph").toString(), QString("favorites"));
        QVERIFY(QMetaObject::invokeMethod(favorite, "clicked"));
        QTRY_VERIFY(starred);
        QTRY_VERIFY(library->page().value("songs").toList().first().toMap().value("starred").toBool());
        QTRY_VERIFY(songAction("favoriteSong_0") && songAction("favoriteSong_0")->property("confirmed").toBool());
        QCOMPARE(songAction("favoriteSong_0")->property("glyph").toString(), QString("filled"));
        QTRY_VERIFY(!songAction("favoriteSong_0")->property("confirmed").toBool());
        QTRY_VERIFY(!songAction("playlistAddAlbum")->property("confirmed").toBool());
        addSong = songAction("playlistAddSong_0");
        QVERIFY(addSong && QMetaObject::invokeMethod(addSong, "clicked"));
        QTRY_VERIFY(!library->playlistLoading());
        library->addToPlaylist("p1");
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(addSong->property("confirmed").toBool());
        auto* secondAdd = songAction("playlistAddSong_1");
        QVERIFY(secondAdd && !secondAdd->property("confirmed").toBool());
        QVERIFY(QMetaObject::invokeMethod(addSong, "clicked"));
        QTRY_VERIFY(!addSong->property("confirmed").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(library->queue(), originalQueue);
        vm.setPageTransitionsEnabled(false);
        library->search("C++ & 100%");
        QTRY_COMPARE(search, QString("C++ & 100%"));
        QTRY_COMPARE(library->page().value("section").toString(), QString("search"));
#ifdef Q_OS_MACOS
        auto* previousTrack = macTrayAction(trayMenu, vm.trText("action.previous"));
        QVERIFY(previousTrack && !previousTrack->isEnabled());
        auto* nextTrack = macTrayAction(trayMenu, vm.trText("action.next"));
        QVERIFY(nextTrack && nextTrack->isEnabled());
        nextTrack->trigger();
#else
        vm.skipWebDavAudioTrack(1);
#endif
        QTRY_VERIFY(streams.contains("s2"));
        QCOMPARE(vm.webDavAudioCurrentName(), QString("Midnight Train"));
#ifdef Q_OS_WIN
        QTRY_COMPARE(title->text(), QString("Midnight Train"));
#elif defined(Q_OS_MACOS)
        QTRY_COMPARE(macNowPlayingSnapshot().value("title").toString(), QString("Midnight Train"));
        QVERIFY(macTrayAction(trayMenu, "Midnight Train"));
        QVERIFY(previousTrack->isEnabled() && !nextTrack->isEnabled());
        QVERIFY(macNowPlayingSnapshot().value("previous").toBool());
        QVERIFY(!macNowPlayingSnapshot().value("next").toBool());
#endif
        QTRY_VERIFY(miniTone().blue() > miniTone().red() + 15);
        QVERIFY(validAuth);
        const auto nextStream = vm.currentPlaybackUrl();
        sourceChanges.clear();
        // Restore from a dragged position, not the default bottom-right corner.
        auto* card = mini->parentItem();
        auto* smallCover = window->findChild<QQuickItem*>("miniPlayerCoverImage");
        QVERIFY(card && smallCover);
        card->setProperty("manuallyPositioned", true);
        card->setPosition(QPointF(73, 125));
        const auto sleeveCenter = smallCover->mapToScene(smallCover->boundingRect().center());
        vm.setPageTransitionsEnabled(true);
        QVERIFY(QMetaObject::invokeMethod(open, "clicked"));
        QTRY_COMPARE(vm.currentView(), QString("player"));
        QVERIFY(motion->isVisible());
        const auto startCenter = coverFrame->mapToScene(coverFrame->boundingRect().center());
        QVERIFY(QLineF(startCenter, sleeveCenter).length() < 2);
        QTRY_VERIFY(!motion->isVisible());
        QCOMPARE(motion->property("expansion").toReal(), 1.0);
        QVERIFY(coverFrame->isVisible() && !mini->isVisible());
        QCOMPARE(sourceChanges.count(), 0);
        vm.minimizeWebDavAudioPlayer();
        QVERIFY(motion->isVisible());
        vm.setPageTransitionsEnabled(false);
        QVERIFY(!motion->isVisible() && mini->isVisible());
        QCOMPARE(card->position(), QPointF(73, 125));
        vm.restoreWebDavAudioPlayer();
        QVERIFY(!motion->isVisible() && coverFrame->isVisible() && !mini->isVisible());
        QCOMPARE(sourceChanges.count(), 0);
        QCOMPARE(vm.currentPlaybackUrl(), nextStream);
        QTRY_VERIFY(tone().blue() > tone().red() + 30);
        QTRY_COMPARE(library->lyricsState(), QString("plain"));
        QCOMPARE(library->lyrics(), QStringList{"Midnight by the river"});
        QCOMPARE(lyricsRequests, QStringList({"s1","s2"}));
        QTRY_COMPARE(lines->property("currentIndex").toInt(), -1);
        QVERIFY(QMetaObject::invokeMethod(toggle, "clicked"));
#ifdef Q_OS_MACOS
        handleMacMediaCommand(*player, vm, MacMediaCommand::Previous);
        QTRY_COMPARE(macNowPlayingSnapshot().value("title").toString(), QString("After Hours"));
#endif
        vm.closePlayerToDetails();
        QVERIFY(library->lyrics().isEmpty());
#ifdef Q_OS_WIN
        QVERIFY(title->text().isEmpty() && artist->text().isEmpty());
#elif defined(Q_OS_MACOS)
        QTRY_VERIFY(macNowPlayingSnapshot().isEmpty());
#else
        QVERIFY(!header->isVisible() && header->text().isEmpty());
#endif
        QCOMPARE(vm.currentView(), QString("navidrome"));
        vm.backToHome();
        QTRY_COMPARE(library->page().value("section").toString(), QString("album"));
        library->browse("artists");
        QTRY_COMPARE(library->page().value("tiles").toList().size(), 36);
        library->changePage(1);
        QCOMPARE(library->page().value("tiles").toList().size(), 4);
        library->openTile(0);
        QTRY_COMPARE(library->page().value("section").toString(), QString("artist"));
        library->browse("playlists");
        QTRY_COMPARE(library->page().value("section").toString(), QString("playlists"));
        auto* manage = window->findChild<QQuickItem*>("playlistManage");
        QVERIFY(manage && manage->isVisible());
        QVERIFY(QMetaObject::invokeMethod(manage, "clicked"));
        name->setProperty("text", "   ");
        QVERIFY(!submit->isEnabled());
        name->setProperty("text", "Empty");
        QVERIFY(QMetaObject::invokeMethod(submit, "clicked"));
        QTRY_VERIFY(!picker->property("visible").toBool() && !library->busy());
        QCOMPARE(playlistWrites.size(), 4);
        QVERIFY(!playlistWrites.last().hasQueryItem("songId"));
        entries.insert(1, QJsonObject{});
        library->openTile(0);
        QTRY_COMPARE(library->page().value("songs").toList().size(), 4);
        library->removePlaylistSong("p1", 3);
        QTRY_COMPARE(library->page().value("songs").toList().size(), 3);
        QCOMPARE(playlistWrites.last().queryItemValue("songIndexToRemove"), QString("4"));
        library->removePlaylistSong("p1", 2);
        QTRY_COMPARE(library->page().value("songs").toList().size(), 2);
        QCOMPARE(playlistWrites.last().queryItemValue("songIndexToRemove"), QString("3"));
        library->choosePlaylist({1, 0});
        QTRY_VERIFY(!library->playlistLoading());
        denyWrite = true;
        library->addToPlaylist("p1");
        QTRY_COMPARE(picker->property("errorKey").toString(), QString("forbidden"));
        QCOMPARE(library->pendingSongCount(), 2);
        denyWrite = false;
        library->addToPlaylist("p1");
        QTRY_COMPARE(library->page().value("songs").toList().size(), 4);
        QCOMPARE(playlistWrites.last().allQueryItemValues("songIdToAdd"), QStringList({"s1","s2"}));
        library->editPlaylist("p1", mixName, "歌单 & C++", true);
        QTRY_COMPARE(library->page().value("detail").toMap().value("name").toString(), mixName);
        QCOMPARE(playlist.value("comment").toString(), QString("歌单 & C++"));
        QVERIFY(playlist.value("public").toBool());
        const auto writes = playlistWrites.size();
        entries.removeFirst();
        library->removePlaylistSong("p1", 0);
        QTRY_COMPARE(library->page().value("songs").toList().size(), 3);
        QCOMPARE(playlistWrites.size(), writes);
        library->deletePlaylist("p1");
        QTRY_COMPARE(library->page().value("section").toString(), QString("playlists"));
        QVERIFY(deleted);
        QCOMPARE(library->page().value("tiles").toList().size(), 2);
        library->openTile(0);
        QTRY_COMPARE(library->page().value("section").toString(), QString("playlist"));
        QVERIFY(!manage->isVisible());
        library->deletePlaylist("p2");
        QVERIFY(!library->playlistSaving());
        QCOMPARE(playlistWrites.size(), writes + 1);
        library->browse("favorites");
        QTRY_COMPARE(library->page().value("section").toString(), QString("favorites"));
        QVERIFY(validAuth);
        vm.backToServices();
        QVERIFY(!library->active());
        QVERIFY(library->queue().isEmpty());
        QVERIFY(vm.currentPlaybackUrl().isEmpty());
        QSignalSpy prompt(&vm, &AppViewModel::passwordRequired);
        vm.selectServiceCard(0);
        QTRY_COMPARE(prompt.size(), 1);
        rejectLogin = true;
        vm.loginSelectedService(password);
        QTRY_VERIFY(!vm.loading() && vm.hasError());
        QVERIFY(!library->active());
        QCOMPARE(vm.currentView(), QString("services"));
        rejectLogin = false;
        vm.loginSelectedService(password);
        QTRY_COMPARE(vm.currentView(), QString("navidrome"));
        vm.backToServices();
#ifdef Q_OS_MACOS
        const auto serviceId = vm.services()->cardAt(0)->server.id;
        const auto cleanup = qScopeGuard([&] { static_cast<void>(CredentialStore::deletePassword(serviceId)); });
        vm.editServiceCard(0);
        vm.setAutoLogin(true);
        vm.setPassword({});
        vm.saveServiceCard();
        QTRY_VERIFY(vm.services()->cardAt(0)->server.autoLogin);
        QVERIFY(CredentialStore::savePassword(serviceId, "user+test", password));
        vm.selectServiceCard(0);
        QTRY_COMPARE(vm.currentView(), QString("navidrome"));
        vm.backToServices();
        QVERIFY(CredentialStore::deletePassword(serviceId));
        vm.selectServiceCard(0);
        QTRY_COMPARE(vm.currentView(), QString("navidrome"));
        QCOMPARE(prompt.size(), 1);
        QVERIFY(validAuth);
        vm.backToServices();
        rejectLogin = true;
        vm.selectServiceCard(0);
        QTRY_COMPARE(prompt.size(), 2);
        QVERIFY(vm.hasError());
        vm.selectServiceCard(0);
        QTRY_COMPARE(prompt.size(), 3);
        QVERIFY(!vm.hasError());
#endif
    }
    void webDavAudioShowsEmbeddedArtworkAndWindowControls()
    {
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg is required for the embedded FLAC artwork fixture");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QProcess encoder;
        encoder.setWorkingDirectory(temporary.path());
        encoder.start(ffmpeg, {"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", "anullsrc=d=30",
                               "-f", "lavfi", "-i", "color=red:s=64x64:r=1:d=1", "-map", "0:a", "-map", "1:v",
                               "-c:a", "flac", "-c:v", "png", "-disposition:v", "attached_pic",
                               "-metadata", "title=Song", "-metadata", "ALBUM ARTIST=Artist", "-metadata", "album=Album",
                               "-metadata", "date=2008", "-metadata", "track=9", "track.flac"});
        QVERIFY(encoder.waitForFinished(10000));
        QVERIFY2(encoder.exitCode() == 0, encoder.readAllStandardError().constData());
        DirectoryEndpoint endpoint;
        QFile track(temporary.filePath("track.flac"));
        QVERIFY(track.open(QIODevice::ReadOnly));
        endpoint.audio = track.readAll();
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        auto service = card("audio-test");
        service.server.baseUrl = QString("http://127.0.0.1:%1/").arg(endpoint.serverPort());
        AppViewModel vm(nullptr, temporary.filePath("cards.db"));
        vm.setAutomaticUpdateCheck(false);
        TrayController tray;
        WindowAppearanceController appearance;
        ThemeSnapshotController snapshot;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("appViewModel", &vm);
        engine.rootContext()->setContextProperty("trayController", &tray);
        engine.rootContext()->setContextProperty("windowAppearanceController", &appearance);
        engine.rootContext()->setContextProperty("themeSnapshotController", &snapshot);
        engine.loadFromModule(QStringLiteral("VibePlayerTest"), QStringLiteral("Main"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        vm.services()->setCards({service});
        vm.editServiceCard(0);
        vm.loginSelectedService("fake-password");
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        auto* player = window->findChild<MpvVideoItem*>();
        QVERIFY(player);
#ifdef Q_OS_MACOS
        attachMacMediaControls(*player, vm);
#elif defined(Q_OS_WIN)
        tray.attachWindowsMenu(vm);
        tray.attachPlayback(vm, *player);
        auto* menu = tray.findChild<QSystemTrayIcon*>()->contextMenu();
        auto* title = menu->findChild<QLabel*>("trayTitle");
        auto* artist = menu->findChild<QLabel*>("trayDetail");
        QVERIFY(title && artist);
#endif
        vm.setWebDavDisplayMode("audio");
        QTRY_COMPARE(vm.currentView(), QString("player"));
        auto* lyricsToggle = window->findChild<QQuickItem*>("audioLyricsToggle");
        QVERIFY(lyricsToggle && !lyricsToggle->isVisible());
        QTRY_COMPARE(player->audioTitle(), QString("Song"));
        QCOMPARE(player->audioArtist(), QString("Artist"));
        QCOMPARE(player->audioAlbum(), QString("Album"));
#ifdef Q_OS_WIN
        QTRY_COMPARE(title->text(), QString("Song"));
        QCOMPARE(artist->text(), QString("Artist"));
#endif
        QCOMPARE(player->audioDate(), QString("2008"));
        QCOMPARE(player->audioTrack(), QString("9"));
        QTRY_VERIFY(!player->audioCoverUrl().isEmpty());
        const auto cover = player->audioCoverUrl();
        QQmlExpression controls(qmlContext(window), window, "windowControlsPanel");
        auto* panel = controls.evaluate().value<QQuickItem*>();
        QVERIFY(panel);
        QCOMPARE(panel->isVisible(), window->property("usesCustomTitleBar").toBool());
        if (panel->isVisible()) QTRY_VERIFY(panel->y() >= 0 && panel->y() + panel->height() <= 64);

        // An image can report Ready while its mask still produces a blank rectangle.
        const auto showsRedCover = [window](const char* name) {
            auto* item = window->findChild<QQuickItem*>(name);
            if (!item || !item->isVisible()) return false;
            const auto frame = window->grabWindow();
            const auto center = (item->mapToScene(item->boundingRect().center()) * frame.devicePixelRatio()).toPoint();
            if (!frame.rect().contains(center)) return false;
            const auto color = frame.pixelColor(center);
            return color.red() > 200 && color.green() < 50 && color.blue() < 50;
        };
        QTRY_VERIFY(showsRedCover("audioCoverImage"));
        vm.minimizeWebDavAudioPlayer();
        QTRY_VERIFY(showsRedCover("miniPlayerCoverImage"));
#ifdef Q_OS_MACOS
        QTRY_VERIFY(macNowPlayingSnapshot().value("cover").toBool());
        const auto metadata = macNowPlayingSnapshot();
        QCOMPARE(metadata.value("title").toString(), QString("Song"));
        QCOMPARE(metadata.value("artist").toString(), QString("Artist"));
        QCOMPARE(metadata.value("album").toString(), QString("Album"));
        QVERIFY(metadata.value("duration").toDouble() > 29);
        QVERIFY(metadata.value("canSeek").toBool());
        QVERIFY(!metadata.value("asset").toBool());
        handleMacMediaCommand(*player, vm, MacMediaCommand::Toggle);
        QTRY_VERIFY(macNowPlayingSnapshot().value("paused").toBool());
        QCOMPARE(macNowPlayingSnapshot().value("rate").toDouble(), 0.0);
        handleMacMediaCommand(*player, vm, MacMediaCommand::Seek, 8);
        QTRY_VERIFY(qAbs(macNowPlayingSnapshot().value("position").toDouble() - 8) < 0.5);
        handleMacMediaCommand(*player, vm, MacMediaCommand::Play);
        QTRY_COMPARE(macNowPlayingSnapshot().value("rate").toDouble(), 1.0);
#endif
        vm.restoreWebDavAudioPlayer();
        QTRY_VERIFY(showsRedCover("audioCoverImage"));
        QCOMPARE(player->audioCoverUrl(), cover);
        vm.setWebDavDisplayMode("default");
    }
    void uploadsCoalesceDirectoryRefreshAndDiscardNavigation_data()
    {
        QTest::addColumn<bool>("leavePage");
        QTest::newRow("burst-refresh-once") << false;
        QTest::newRow("navigation-discards-refresh") << true;
    }
    void uploadsCoalesceDirectoryRefreshAndDiscardNavigation()
    {
        QFETCH(bool, leavePage);
        QTemporaryDir temporary;
        DirectoryEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));
        auto service = card("refresh-test");
        service.server.baseUrl = QString("http://127.0.0.1:%1/").arg(endpoint.serverPort());
        AppViewModel vm(nullptr, temporary.filePath("cards.db"));
        vm.services()->setCards({service});
        vm.editServiceCard(0);
        vm.loginSelectedService("fake-password");
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        QCOMPARE(endpoint.lists, 1);
        QList<QUrl> files;
        const int uploadCount = leavePage ? 1 : 3;
        for (int i = 0; i < uploadCount; ++i) {
            QFile file(temporary.filePath(QString("file-%1.txt").arg(i)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("test"), qint64(4));
            files.append(QUrl::fromLocalFile(file.fileName()));
        }
        vm.uploadWebDavFiles(files);
        QCOMPARE(vm.currentView(), QString("webdav"));
        QCOMPARE(vm.activeTransferCount(), uploadCount);
        // Refresh the directory while PUT is still pending.
        vm.refreshWebDavDirectory();
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        QCOMPARE(endpoint.lists, 2);
        // PUTs run serially. Keep them in one debounce window even when the
        // runner takes longer than the normal interval to start the next PUT.
        auto* refresh = vm.findChild<QTimer*>("webDavRefreshTimer");
        QVERIFY(refresh);
        QVERIFY(refresh->isSingleShot());
        QVERIFY(!refresh->isActive());
        const int interval = refresh->interval();
        QCOMPARE(interval, 200);
        QSignalSpy refreshTimeouts(refresh, &QTimer::timeout);
        refresh->setInterval(60'000);
        endpoint.allowUploads = true;
        QTRY_COMPARE(endpoint.uploads, uploadCount);
        QTRY_COMPARE(vm.activeTransferCount(), 0);
        QCOMPARE(vm.failedTransferCount(), 0);
        QCOMPARE(vm.completedTransferCount(), uploadCount);
        QVERIFY(refresh->isActive());
        QCOMPARE(endpoint.lists, 2);
        if (leavePage) vm.openSettings();
        // Changing the interval restarts the timer armed by the actual upload.
        refresh->setInterval(interval);
        QTRY_COMPARE(refreshTimeouts.size(), 1);
        if (!leavePage) {
            QTRY_COMPARE(endpoint.lists, 3);
        }
        QTest::qWait(interval * 2);
        QCOMPARE(refreshTimeouts.size(), 1);
        QCOMPARE(endpoint.lists, leavePage ? 2 : 3);
        QCOMPARE(vm.currentView(), QString(leavePage ? "settings" : "webdav"));
        QVERIFY(!vm.hasError());
    }
    void loadingCardBindingFollowsPendingCardAndNavigation()
    {
        QTemporaryDir temporary;
        AppViewModel vm(nullptr, temporary.filePath("unused.db"));
        vm.services()->setCards({card("first"), card("second")});
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("vm", &vm);
        QQmlComponent component(&engine);
        component.setData("import QtQml; QtObject { property string selected: vm.loadingServiceCardId }", QUrl());
        QScopedPointer<QObject> binding(component.create());
        QVERIFY2(binding, qPrintable(component.errorString()));
        QCOMPARE(binding->property("selected").toString(), QString());
        vm.selectServiceCard(0);
        QCOMPARE(binding->property("selected").toString(), QString("first"));
        QVERIFY(vm.loading());
        // Replacing the pending card without changing loading used to leave
        // QML's cached binding on the old ID.
        vm.editServiceCard(1);
        QVERIFY(vm.loading());
        QCOMPARE(binding->property("selected").toString(), QString("second"));
        vm.openSettings();
        QCOMPARE(binding->property("selected").toString(), QString());
        QTest::qWait(40);
        QCOMPARE(vm.currentView(), QString("settings"));
        QVERIFY(!vm.loading());
        QVERIFY(!QFile::exists(temporary.filePath("unused.db")));
    }
    void backgroundSnapshotPreservesPrivacyOnLock()
    {
        QTemporaryDir temporary;
        const auto path = temporary.filePath("cards.db");
        SessionRepository repository("viewmodel_test_seed", path);
        QVERIFY(repository.initialize());
        QVERIFY(repository.saveServer(card("public").server));
        QVERIFY(repository.saveServer(card("private", true).server));
        AppViewModel vm(nullptr, path);
        vm.backToServices();
        QTRY_COMPARE(vm.services()->count(), 1);
        QCOMPARE(vm.services()->cardAt(0)->server.id, QString("public"));
        QVERIFY(vm.changePrivacyPin({}, "1234", "1234"));
        QVERIFY(vm.unlockPrivacyMode("1234"));
        QTRY_COMPARE(vm.services()->count(), 2);
        QTRY_VERIFY(!vm.globalHistoryLoading());
        QVERIFY(!vm.hasError());
#ifdef Q_OS_MACOS
        DirectoryEndpoint endpoint;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost));
        auto privateCard = card(QUuid::createUuid().toString(QUuid::WithoutBraces), true);
        privateCard.server.baseUrl = QString("http://127.0.0.1:%1/").arg(endpoint.serverPort());
        privateCard.server.autoLogin = true;
        QVERIFY(repository.saveServer(privateCard.server));
        const auto cleanup = qScopeGuard([&] { static_cast<void>(repository.deleteServer(privateCard.server.id, true)); });
        vm.services()->setCards({privateCard});
        vm.editServiceCard(0);
        vm.loginSelectedService("private-fixture");
        QTRY_VERIFY(vm.currentView() == "webdav" && !vm.loading());
        QVERIFY(CredentialStore::deletePassword(privateCard.server.id));
        vm.backToServices();
        vm.exitPrivacyMode();
        QVERIFY(vm.unlockPrivacyMode("1234"));
        QTRY_COMPARE(vm.services()->count(), 3);
        QSignalSpy prompts(&vm, &AppViewModel::passwordRequired);
        for (int row = 0; row < vm.services()->count(); ++row) {
            if (vm.services()->cardAt(row)->server.id == privateCard.server.id) vm.selectServiceCard(row);
        }
        vm.serviceCardTransitionExpanded();
        QTRY_COMPARE(prompts.size(), 1);
        QVERIFY(repository.deleteServer(privateCard.server.id, true));
#endif
        vm.backToServices(); // A private-mode refresh is now queued/in flight.
        vm.exitPrivacyMode();
        QCOMPARE(vm.services()->count(), 1); // No event-loop turn is needed to hide it.
        QCOMPARE(vm.services()->cardAt(0)->server.id, QString("public"));
        QTest::qWait(200);
        QCOMPARE(vm.services()->count(), 1);
        QCOMPARE(vm.privacyCards()->count(), 2); // Management metadata keeps its existing policy.
    }
    void webDavUiStagesWorkEndToEnd()
    {
        // Local mock WebDAV server with root folder, subfolder, videos, cover PNG, audio, and quota.
        class RichWebDavEndpoint final : public QTcpServer {
        public:
            int propfinds = 0;
            int coverGets = 0;
            QByteArray pngBytes;
        protected:
            void incomingConnection(qintptr handle) override
            {
                auto* socket = new QTcpSocket(this);
                socket->setSocketDescriptor(handle);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                    const auto req = socket->readAll();
                    const auto line = req.left(req.indexOf("\r\n"));
                    const auto parts = line.split(' ');
                    if (parts.size() < 2) return;
                    const auto method = parts[0];
                    const auto path = parts[1];
                    if (method == "PROPFIND") {
                        ++propfinds;
                        QByteArray xml;
                        if (path.startsWith("/Sub")) {
                            xml = R"(<?xml version="1.0" encoding="utf-8"?>
<D:multistatus xmlns:D="DAV:">
  <D:response><D:href>/Sub/</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:resourcetype><D:collection/></D:resourcetype></D:prop></D:propstat></D:response>
  <D:response><D:href>/Sub/Inside.mkv</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>Inside.mkv</D:displayname><D:getcontentlength>500</D:getcontentlength></D:prop></D:propstat></D:response>
</D:multistatus>)";
                        } else {
                            xml = R"(<?xml version="1.0" encoding="utf-8"?>
<D:multistatus xmlns:D="DAV:">
  <D:response><D:href>/</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:resourcetype><D:collection/></D:resourcetype>
      <D:quota-used-bytes>2048</D:quota-used-bytes>
      <D:quota-available-bytes>8192</D:quota-available-bytes></D:prop></D:propstat></D:response>
  <D:response><D:href>/Sub/</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>Sub</D:displayname><D:resourcetype><D:collection/></D:resourcetype></D:prop></D:propstat></D:response>
  <D:response><D:href>/Episode%2010.mkv</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>Episode 10.mkv</D:displayname><D:getcontentlength>2000</D:getcontentlength>
      <D:getlastmodified>Tue, 02 Jan 2024 10:00:00 GMT</D:getlastmodified></D:prop></D:propstat></D:response>
  <D:response><D:href>/Episode%202.mkv</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>Episode 2.mkv</D:displayname><D:getcontentlength>1000</D:getcontentlength>
      <D:getlastmodified>Wed, 03 Jan 2024 10:00:00 GMT</D:getlastmodified></D:prop></D:propstat></D:response>
  <D:response><D:href>/Episode%202.png</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>Episode 2.png</D:displayname><D:getcontenttype>image/png</D:getcontenttype>
      <D:getcontentlength>128</D:getcontentlength></D:prop></D:propstat></D:response>
  <D:response><D:href>/secret.m3u8sp</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>secret.m3u8sp</D:displayname><D:getcontentlength>4096</D:getcontentlength></D:prop></D:propstat></D:response>
  <D:response><D:href>/Song%20A.mp3</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>Song A.mp3</D:displayname><D:getcontenttype>audio/mpeg</D:getcontenttype>
      <D:getcontentlength>300</D:getcontentlength></D:prop></D:propstat></D:response>
  <D:response><D:href>/Song%20B.mp3</D:href><D:propstat><D:status>HTTP/1.1 200 OK</D:status>
    <D:prop><D:displayname>Song B.mp3</D:displayname><D:getcontenttype>audio/mpeg</D:getcontenttype>
      <D:getcontentlength>400</D:getcontentlength></D:prop></D:propstat></D:response>
</D:multistatus>)";
                        }
                        socket->write("HTTP/1.1 207 Multi-Status\r\nContent-Type: application/xml\r\nContent-Length: "
                                      + QByteArray::number(xml.size()) + "\r\nConnection: close\r\n\r\n" + xml);
                    } else if (method == "GET" && path == "/Episode%202.png") {
                        ++coverGets;
                        socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: "
                                      + QByteArray::number(pngBytes.size()) + "\r\nConnection: close\r\n\r\n" + pngBytes);
                    } else {
                        socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    }
                    socket->disconnectFromHost();
                });
            }
        };

        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        // Create a tiny valid 2x2 PNG in memory.
        QImage img(2, 2, QImage::Format_ARGB32);
        img.fill(Qt::blue);
        QByteArray png;
        QBuffer buf(&png);
        QVERIFY(buf.open(QIODevice::WriteOnly));
        QVERIFY(img.save(&buf, "PNG"));

        RichWebDavEndpoint endpoint;
        endpoint.pngBytes = png;
        QVERIFY(endpoint.listen(QHostAddress::LocalHost, 0));

        auto service = card("webdav-stages");
        service.server.serviceType = ServiceType::WebDAV;
        service.server.baseUrl = QString("http://127.0.0.1:%1/").arg(endpoint.serverPort());
        service.server.username = QStringLiteral("alice");

        AppViewModel vm(nullptr, temporary.filePath("cards.db"));
        vm.services()->setCards({service});
        vm.editServiceCard(0);
        vm.loginSelectedService("secret");

        auto* dav = vm.webDav();
        QVERIFY(dav);
        QTRY_VERIFY(vm.currentView() == "webdav" && !dav->directoryLoading() && dav->hasLoadedOnce());

        // Stage 1: Single PROPFIND loaded items + RFC 4331 quota.
        QCOMPARE(endpoint.propfinds, 1);
        QVERIFY(dav->hasQuota());
        QCOMPARE(dav->quotaUsedBytes(), qint64(2048));
        QCOMPARE(dav->quotaAvailableBytes(), qint64(8192));
        QCOMPARE(dav->folderCount(), 1);
        QCOMPARE(dav->videoCount(), 3);
        QCOMPARE(dav->audioCount(), 2);

        // Stage 1: Natural sorting (folders first, Episode 2 before Episode 10) + zero extra PROPFIND.
        QCOMPARE(dav->items()->itemAt(0)->name, QStringLiteral("Sub"));
        const int ep2Row = dav->items()->rowForUrl(QUrl(service.server.baseUrl + QStringLiteral("Episode%202.mkv")));
        const int ep10Row = dav->items()->rowForUrl(QUrl(service.server.baseUrl + QStringLiteral("Episode%2010.mkv")));
        QVERIFY(ep2Row > 0 && ep10Row > ep2Row);

        // Sort by size descending: secret.m3u8sp (4096) > Episode 10 (2000) > Episode 2 (1000).
        dav->setSort(QStringLiteral("size"), false);
        QCOMPARE(dav->items()->itemAt(0)->name, QStringLiteral("Sub")); // folder stays first
        QCOMPARE(dav->items()->itemAt(1)->name, QStringLiteral("secret.m3u8sp"));
        QCOMPARE(dav->items()->itemAt(2)->name, QStringLiteral("Episode 10.mkv"));
        dav->setSort(QStringLiteral("name"), true);

        // Stage 1: M3U8SP privacy-aware search (hidden metadata must not match search!).
        const QUrl encUrl(service.server.baseUrl + QStringLiteral("secret.m3u8sp"));
        dav->onM3u8sMetadataResolved(encUrl, QStringLiteral("8F3A92BC"), QStringLiteral("Interstellar.mkv"));
        vm.setWebDavShowM3u8sSourceFileName(false);
        vm.setWebDavShowM3u8sIdentifier(false);
        dav->setSearchQuery(QStringLiteral("Interstellar"));
        QCOMPARE(dav->items()->count(), 0);
        dav->setSearchQuery(QStringLiteral("8F3A"));
        QCOMPARE(dav->items()->count(), 0);
        vm.setWebDavShowM3u8sSourceFileName(true);
        dav->setSearchQuery(QStringLiteral("Interstellar"));
        QCOMPARE(dav->items()->count(), 1);
        dav->clearSearch();
        QCOMPARE(endpoint.propfinds, 1);

        // Stage 1: Independent layout memory per section + Video mode shows ONLY videos (no folders).
        QCOMPARE(dav->viewLayout(), QStringLiteral("list"));
        dav->setSection(QStringLiteral("video"));
        QCOMPARE(dav->viewLayout(), QStringLiteral("grid"));
        QCOMPARE(dav->folders()->count(), 0);
        QCOMPARE(dav->items()->count(), 3);
        for (int i = 0; i < dav->items()->count(); ++i) {
            QVERIFY(!dav->items()->itemAt(i)->directory);
            QVERIFY(dav->items()->itemAt(i)->playable);
        }
        dav->setViewLayout(QStringLiteral("list"));
        dav->setSection(QStringLiteral("all"));
        QCOMPARE(dav->viewLayout(), QStringLiteral("list"));
        QCOMPARE(dav->folders()->count(), 1);
        dav->setSection(QStringLiteral("video"));
        QCOMPARE(dav->viewLayout(), QStringLiteral("list"));
        dav->setViewLayout(QStringLiteral("grid"));

        // Stage 2: Same-directory cover matching & async download + Continue Watching.
        const QUrl ep2Url(service.server.baseUrl + QStringLiteral("Episode%202.mkv"));
        const auto ep2Item = dav->items()->itemByUrl(ep2Url);
        QVERIFY(ep2Item.has_value());
        QVERIFY(ep2Item->coverRemoteUrl.isValid());
        dav->requestCoverForUrl(WebDavItemListModel::canonicalUrlKey(ep2Item->coverRemoteUrl));
        QTRY_VERIFY(!dav->items()->itemByUrl(ep2Url)->coverLocalUrl.isEmpty());
        QCOMPARE(endpoint.coverGets, 1);

        dav->recordVideoProgress(service.server.id, ep2Url, QStringLiteral("Episode 2.mkv"),
                                 120, 600, false, false, false);
        QCOMPARE(dav->continueWatching().size(), 1);
        QCOMPARE(dav->savedResumePositionFor(ep2Url), qint64(120));

        // Stage 3: Switching to Music section shows ONLY audio files (no folders) and does NOT auto-play;
        // playing builds a decoupled queue that survives folder nav!
        dav->setSection(QStringLiteral("audio"));
        QCOMPARE(dav->folders()->count(), 0);
        QCOMPARE(dav->items()->count(), 2);
        for (int i = 0; i < dav->items()->count(); ++i) {
            QVERIFY(!dav->items()->itemAt(i)->directory);
            QVERIFY(dav->items()->itemAt(i)->audioPlayable);
        }
        QVERIFY(!vm.webDavAudioPlaybackActive());
        const auto songAUrl = WebDavItemListModel::canonicalUrlKey(QUrl(service.server.baseUrl + QStringLiteral("Song%20A.mp3")));
        dav->playAudioByUrl(songAUrl);
        QVERIFY(vm.webDavAudioPlaybackActive());
        QCOMPARE(vm.webDavAudioQueue()->count(), 2);
        QCOMPARE(dav->currentPlayingAudioUrl(), songAUrl);
        vm.minimizeWebDavAudioPlayer();
        QCOMPARE(vm.currentView(), QStringLiteral("webdav"));

        // Switch back to All Files and navigate into Sub/ while audio is playing: audio MUST keep playing!
        dav->setSection(QStringLiteral("all"));
        dav->saveViewportState(240.0, QString());
        const auto subUrl = WebDavItemListModel::canonicalUrlKey(QUrl(service.server.baseUrl + QStringLiteral("Sub/")));
        dav->openItemByUrl(subUrl);
        QTRY_VERIFY(!dav->directoryLoading() && dav->currentPath() == QStringLiteral("/Sub/"));
        QVERIFY(vm.webDavAudioPlaybackActive());
        QCOMPARE(vm.webDavAudioQueue()->count(), 2);
        QCOMPARE(dav->currentPlayingAudioUrl(), songAUrl);
        QVERIFY(dav->canGoBack());
        QVERIFY(dav->goBack());
        QTRY_VERIFY(!dav->directoryLoading() && dav->currentPath() == QStringLiteral("/"));
        QCOMPARE(dav->pendingRestoreScrollY(), 240.0);
        QVERIFY(dav->canGoForward());

        // Stage 4: Details drawer, on-demand media probe cache, & Favorites / Recent visits.
        const auto ep2Before = dav->items()->itemByUrl(ep2Url);
        QVERIFY(ep2Before.has_value());
        const auto ep2Revision = ep2Before->etag + QLatin1Char('|') + ep2Before->lastModified
            + QLatin1Char('|') + QString::number(ep2Before->size);
        dav->onMediaProbeResolved(ep2Url, ep2Revision, WebDavMediaProbeResult {
            .state = QStringLiteral("ready"),
            .durationSeconds = 3600,
            .width = 3840,
            .height = 2160,
            .videoCodec = QStringLiteral("hevc"),
            .audioCodec = QStringLiteral("eac3"),
            .bitrate = 18500000,
            .hdr = true,
            .audioTrackCount = 2,
            .subtitleTrackCount = 3,
        });
        dav->openDetailsByUrl(WebDavItemListModel::canonicalUrlKey(ep2Url));
        QVERIFY(dav->detailsOpen());
        QCOMPARE(dav->selectedItem().value(QStringLiteral("name")).toString(), QStringLiteral("Episode 2.mkv"));
        QCOMPARE(dav->selectedItem().value(QStringLiteral("mediaProbeState")).toString(), QStringLiteral("ready"));
        QCOMPARE(dav->selectedItem().value(QStringLiteral("videoWidth")).toInt(), 3840);
        QCOMPARE(dav->selectedItem().value(QStringLiteral("videoHeight")).toInt(), 2160);
        QCOMPARE(dav->selectedItem().value(QStringLiteral("videoCodec")).toString(), QStringLiteral("hevc"));
        QVERIFY(dav->selectedItem().value(QStringLiteral("hdr")).toBool());
        QCOMPARE(dav->selectedItem().value(QStringLiteral("subtitleTrackCount")).toInt(), 3);
        dav->toggleFavoriteByUrl(WebDavItemListModel::canonicalUrlKey(ep2Url));
        QCOMPARE(dav->favorites().size(), 1);
        QVERIFY(dav->selectedItem().value(QStringLiteral("favorite")).toBool());
        dav->closeDetails();
        QVERIFY(!dav->detailsOpen());
        QVERIFY(!dav->recentVisits().isEmpty());
        dav->clearRecentVisits();
        QVERIFY(dav->recentVisits().isEmpty());

        // Stage 4: Inline Transfers sidebar section keeps WebDAV view & audio intact and goes back cleanly.
        dav->setSection(QStringLiteral("video"));
        dav->setSection(QStringLiteral("transfers"));
        QCOMPARE(vm.currentView(), QStringLiteral("webdav"));
        QCOMPARE(dav->section(), QStringLiteral("transfers"));
        QVERIFY(vm.webDavAudioPlaybackActive());
        QVERIFY(dav->goBack());
        QCOMPARE(dav->section(), QStringLiteral("video"));
    }
};

QTEST_MAIN(AppViewModelStateTest)
#include "AppViewModelStateTest.moc"
