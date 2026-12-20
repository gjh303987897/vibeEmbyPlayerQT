#include "viewmodels/WebDavItemListModel.h"

#include <QSignalSpy>
#include <QTest>

#include <utility>
#include <vector>

namespace {
WebDavItem item(QString name, bool directory, bool playable)
{
    return WebDavItem {
        .name = std::move(name),
        .directory = directory,
        .playable = playable,
    };
}

WebDavItem audioItem(QString name)
{
    return WebDavItem {
        .name = std::move(name),
        .audioPlayable = true,
    };
}
}

class WebDavItemListModelTest final : public QObject {
    Q_OBJECT

private slots:
    void defaultModeShowsEveryItem();
    void videoModeShowsOnlyVideos();
    void newDirectoryContentsRespectCurrentMode();
    void audioModeShowsOnlyAudioFiles();
    void naturalSortOrdersNumericNamesConsistently();
    void mediaMetadataUpdatesRoles();
    void encryptedHlsRoleIsExposed();
    void identifierPreviewCanBeUpdatedAfterListing();
};

void WebDavItemListModelTest::defaultModeShowsEveryItem()
{
    WebDavItemListModel model;
    model.setItems({
        item(QStringLiteral("Movies"), true, false),
        item(QStringLiteral("film.mkv"), false, true),
        item(QStringLiteral("notes.txt"), false, false),
    });

    QCOMPARE(model.count(), 3);
    QVERIFY(!model.videoMode());
    QCOMPARE(model.itemAt(2)->name, QStringLiteral("notes.txt"));
}

void WebDavItemListModelTest::videoModeShowsOnlyVideos()
{
    WebDavItemListModel model;
    model.setItems({
        item(QStringLiteral("Movies"), true, false),
        item(QStringLiteral("film.mkv"), false, true),
        audioItem(QStringLiteral("soundtrack.flac")),
        item(QStringLiteral("notes.txt"), false, false),
        item(QStringLiteral("Artwork"), true, false),
    });
    QSignalSpy countSpy(&model, &WebDavItemListModel::countChanged);

    model.setVideoMode(true);

    QCOMPARE(countSpy.count(), 1);
    QCOMPARE(model.count(), 1);
    QVERIFY(model.videoMode());
    QCOMPARE(model.itemAt(0)->name, QStringLiteral("film.mkv"));
    QVERIFY(!model.itemAt(1).has_value());

    model.setVideoMode(false);
    QCOMPARE(model.count(), 5);
    QCOMPARE(model.itemAt(0)->name, QStringLiteral("Artwork"));
    QCOMPARE(model.itemAt(1)->name, QStringLiteral("Movies"));
    QCOMPARE(model.itemAt(4)->name, QStringLiteral("soundtrack.flac"));
}

void WebDavItemListModelTest::newDirectoryContentsRespectCurrentMode()
{
    WebDavItemListModel model;
    model.setVideoMode(true);
    model.setItems({
        item(QStringLiteral("readme.pdf"), false, false),
        item(QStringLiteral("Series"), true, false),
        item(QStringLiteral("episode.mp4"), false, true),
    });

    QCOMPARE(model.count(), 1);
    QCOMPARE(model.itemAt(0)->name, QStringLiteral("episode.mp4"));

    model.clear();
    QCOMPARE(model.count(), 0);
    QVERIFY(model.videoMode());
}

void WebDavItemListModelTest::audioModeShowsOnlyAudioFiles()
{
    WebDavItemListModel model;
    model.setItems({
        item(QStringLiteral("film.mkv"), false, true),
        audioItem(QStringLiteral("track.flac")),
        item(QStringLiteral("notes.txt"), false, false),
        audioItem(QStringLiteral("track-two.mp3")),
    });

    model.setDisplayMode(QStringLiteral("audio"));

    QCOMPARE(model.count(), 2);
    QVERIFY(model.audioMode());
    QCOMPARE(model.itemAt(0)->name, QStringLiteral("track-two.mp3"));
    QCOMPARE(model.itemAt(1)->name, QStringLiteral("track.flac"));

    model.setItems({
        audioItem(QStringLiteral("next-folder-track.ogg")),
        item(QStringLiteral("Series"), true, false),
        item(QStringLiteral("episode.mp4"), false, true),
    });
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.itemAt(0)->name, QStringLiteral("next-folder-track.ogg"));
}

void WebDavItemListModelTest::naturalSortOrdersNumericNamesConsistently()
{
    WebDavItemListModel model;
    model.setItems({
        item(QStringLiteral("Episode 10.mkv"), false, true),
        item(QStringLiteral("Episode 2.mkv"), false, true),
        item(QStringLiteral("Episode 1.mkv"), false, true),
    });

    QCOMPARE(model.count(), 3);
    QCOMPARE(model.itemAt(0)->name, QStringLiteral("Episode 1.mkv"));
    QCOMPARE(model.itemAt(1)->name, QStringLiteral("Episode 2.mkv"));
    QCOMPARE(model.itemAt(2)->name, QStringLiteral("Episode 10.mkv"));
}

void WebDavItemListModelTest::mediaMetadataUpdatesRoles()
{
    auto video = item(QStringLiteral("clip.mkv"), false, true);
    video.url = QUrl(QStringLiteral("https://example.invalid/media/clip.mkv"));
    WebDavItemListModel model;
    model.setItems({ video });
    QSignalSpy dataChangedSpy(&model, &QAbstractItemModel::dataChanged);

    model.setMediaMetadata(video.url, QStringLiteral("etag-1||1024"), 720, 1920, 1080,
                           QStringLiteral("h264"), QStringLiteral("aac"), 4200000, false, 1, 2,
                           QStringLiteral("ready"));

    QCOMPARE(dataChangedSpy.count(), 1);
    const auto idx = model.index(0, 0);
    QCOMPARE(model.data(idx, WebDavItemListModel::MediaDurationRole).toLongLong(), qint64(720));
    QCOMPARE(model.data(idx, WebDavItemListModel::VideoWidthRole).toInt(), 1920);
    QCOMPARE(model.data(idx, WebDavItemListModel::VideoHeightRole).toInt(), 1080);
    QCOMPARE(model.data(idx, WebDavItemListModel::VideoCodecRole).toString(), QStringLiteral("h264"));
    QCOMPARE(model.data(idx, WebDavItemListModel::AudioCodecRole).toString(), QStringLiteral("aac"));
    QCOMPARE(model.data(idx, WebDavItemListModel::MediaProbeStateRole).toString(), QStringLiteral("ready"));
    QCOMPARE(model.data(idx, WebDavItemListModel::SubtitleTrackCountRole).toInt(), 2);
}

void WebDavItemListModelTest::encryptedHlsRoleIsExposed()
{
    auto encrypted = item(QStringLiteral("movie.m3u8s"), false, true);
    encrypted.encryptedHls = true;
    WebDavItemListModel model;
    model.setItems({ encrypted });

    const auto index = model.index(0, 0);
    QVERIFY(model.data(index, WebDavItemListModel::EncryptedHlsRole).toBool());
    QCOMPARE(model.roleNames().value(WebDavItemListModel::EncryptedHlsRole),
             QByteArrayLiteral("encryptedHls"));
}

void WebDavItemListModelTest::identifierPreviewCanBeUpdatedAfterListing()
{
    auto encrypted = item(QStringLiteral("movie.m3u8s"), false, true);
    encrypted.url = QUrl(QStringLiteral("https://example.invalid/media/movie.m3u8s"));
    encrypted.encryptedHls = true;
    WebDavItemListModel model;
    model.setItems({ encrypted });
    QSignalSpy dataChangedSpy(&model, &QAbstractItemModel::dataChanged);

    const auto preview = QStringLiteral("AAAAAAAAAAAAAAAA...AAAAAAAAAAAA");
    const auto sourceFileName = QStringLiteral("Original Movie.mkv");
    model.setM3u8sMetadata(encrypted.url, preview, sourceFileName);

    QCOMPARE(dataChangedSpy.count(), 1);
    QCOMPARE(model.data(model.index(0, 0), WebDavItemListModel::IdentifierPreviewRole).toString(),
             preview);
    QCOMPARE(model.itemAt(0)->identifierPreview, preview);
    QCOMPARE(model.data(model.index(0, 0), WebDavItemListModel::SourceFileNameRole).toString(),
             sourceFileName);
    QCOMPARE(model.itemAt(0)->sourceFileName, sourceFileName);
    QCOMPARE(model.roleNames().value(WebDavItemListModel::IdentifierPreviewRole),
             QByteArrayLiteral("identifierPreview"));
    QCOMPARE(model.roleNames().value(WebDavItemListModel::SourceFileNameRole),
             QByteArrayLiteral("sourceFileName"));

    model.setDisplayMode(QStringLiteral("video"));
    QCOMPARE(model.itemAt(0)->identifierPreview, preview);
    QCOMPARE(model.itemAt(0)->sourceFileName, sourceFileName);
}

QTEST_MAIN(WebDavItemListModelTest)

#include "WebDavItemListModelTest.moc"
