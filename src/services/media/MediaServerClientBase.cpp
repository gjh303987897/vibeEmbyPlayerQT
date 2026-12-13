#include "services/media/MediaServerClientBase.h"

#include "models/MediaPerson.h"
#include "utils/JsonUtils.h"

#include <QJsonDocument>
#include <QCoreApplication>
#include <QDate>
#include <QPointer>
#include <QRegularExpression>
#include <QJsonValue>
#include <QFutureWatcher>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include <algorithm>
#include <functional>
#include <utility>

namespace {
QString collectionTypeLabel(const QString& collectionType, const QString& itemType)
{
    if (!collectionType.isEmpty()) {
        return collectionType;
    }
    return itemType;
}

QString stringListFromArray(const QJsonArray& array)
{
    QStringList values;
    for (const auto& value : array) {
        const auto text = value.toString().trimmed();
        if (!text.isEmpty()) {
            values.push_back(text);
        }
    }
    return values.join(QStringLiteral(", "));
}

QString videoRange(const QJsonObject& stream)
{
    const auto range = jsonStringAny(stream, {"VideoRangeType", "videoRangeType", "ExtendedVideoType", "extendedVideoType"}).toUpper();
    if (range == "DOLBYVISION" || (range.startsWith("DOVI") && range != "DOVIINVALID")) return "Dolby Vision";
    if (range == "HDR10PLUS") return "HDR10+";
    if (range == "HDR10" || range == "SDR") return range;
    if (range == "HLG" || range == "HYPERLOGGAMMA") return "HLG";
    const auto fallback = jsonStringAny(stream, {"VideoRange", "videoRange"}).toUpper();
    return fallback == "HDR" || fallback == "SDR" ? fallback : QString{};
}

std::optional<bool> streamFlag(const QJsonObject& stream, const QString& key, const QString& alternate)
{
    const auto value = stream.value(key).isBool() ? stream.value(key) : stream.value(alternate);
    if (!value.isBool()) return std::nullopt;
    return value.toBool();
}

QList<MediaStreamInfo> mediaStreams(const QJsonObject& item)
{
    auto streams = item.value("MediaStreams").toArray(item.value("mediaStreams").toArray());
    if (streams.isEmpty()) {
        const auto sources = item.value("MediaSources").toArray(item.value("mediaSources").toArray());
        if (sources.isEmpty()) return {};
        const auto first = sources.first().toObject();
        streams = first.value("MediaStreams").toArray(first.value("mediaStreams").toArray());
    }
    QList<MediaStreamInfo> result;
    for (const auto& entry : streams) {
        const auto stream = entry.toObject();
        const auto type = jsonStringAny(stream, {"Type", "type"}).toLower();
        if (type != "video" && type != "audio") continue;
        MediaStreamInfo info;
        info.video = type == "video";
        info.isDefault = jsonBoolAny(stream, {"IsDefault", "isDefault"});
        info.external = streamFlag(stream, "IsExternal", "isExternal");
        info.displayTitle = jsonStringAny(stream, {"DisplayTitle", "displayTitle"}).simplified();
        info.title = jsonStringAny(stream, {"Title", "title"}).simplified();
        info.codec = jsonStringAny(stream, {"Codec", "codec"}).trimmed().toUpper();
        info.profile = jsonStringAny(stream, {"Profile", "profile"});
        info.bitRate = jsonInt64Any(stream, {"BitRate", "bitRate"});
        info.bitDepth = jsonIntAny(stream, {"BitDepth", "bitDepth"});
        if (info.video) {
            info.width = jsonIntAny(stream, {"Width", "width"});
            info.height = jsonIntAny(stream, {"Height", "height"});
            info.frameRate = jsonDoubleAny(stream, {"AverageFrameRate", "averageFrameRate"});
            if (info.frameRate <= 0) info.frameRate = jsonDoubleAny(stream, {"RealFrameRate", "realFrameRate"});
            info.range = videoRange(stream);
            info.level = jsonDoubleAny(stream, {"Level", "level"});
            info.aspectRatio = jsonStringAny(stream, {"AspectRatio", "aspectRatio"});
            info.interlaced = streamFlag(stream, "IsInterlaced", "isInterlaced");
            info.primaries = jsonStringAny(stream, {"ColorPrimaries", "colorPrimaries"});
            info.colorSpace = jsonStringAny(stream, {"ColorSpace", "colorSpace"});
            info.transfer = jsonStringAny(stream, {"ColorTransfer", "colorTransfer"});
            info.pixelFormat = jsonStringAny(stream, {"PixelFormat", "pixelFormat"});
        } else {
            info.language = jsonStringAny(stream, {"DisplayLanguage", "displayLanguage", "LocalizedLanguage", "localizedLanguage", "Language", "language"});
            info.layout = jsonStringAny(stream, {"ChannelLayout", "channelLayout"});
            info.channels = jsonIntAny(stream, {"Channels", "channels"});
            info.sampleRate = jsonIntAny(stream, {"SampleRate", "sampleRate"});
        }
        result.append(std::move(info));
    }
    return result;
}

QStringList streamBadges(const QList<MediaStreamInfo>& streams)
{
    const auto video = std::ranges::find_if(streams, [](const auto& s) { return s.video && !s.external.value_or(false); });
    auto audio = std::ranges::find_if(streams, [](const auto& s) { return !s.video && s.isDefault; });
    if (audio == streams.end()) audio = std::ranges::find(streams, false, &MediaStreamInfo::video);
    QStringList badges;
    if (video != streams.end()) {
        if (video->width >= 7680 || video->height >= 4320) badges << "8K";
        else if (video->width >= 3840 || video->height >= 2160) badges << "4K UHD";
        else if (video->width >= 1920 || video->height >= 1080) badges << "1080p";
        else if (video->width >= 1280 || video->height >= 720) badges << "720p";
        if (!video->range.isEmpty() && video->range != "SDR") badges << video->range;
        auto codec = video->codec;
        if (codec == "H264") codec = "H.264";
        if (codec == "H265") codec = "HEVC";
        if (!codec.isEmpty()) badges << codec.left(12);
        if (video->bitDepth == 10 || video->bitDepth == 12)
            badges << QStringLiteral("%1 bit").arg(video->bitDepth);
    }

    if (audio == streams.end()) return badges;
    auto sound = audio->codec;
    const auto& audioTitle = audio->displayTitle.isEmpty() ? audio->profile : audio->displayTitle;
    if (audioTitle.contains("Atmos", Qt::CaseInsensitive)) sound = "Dolby Atmos";
    else if (sound == "TRUEHD") sound = "TrueHD";
    else if (sound == "EAC3") sound = "E-AC-3";
    if (!sound.isEmpty()) {
        const auto layout = audio->layout.section('(', 0, 0);
        if (!layout.isEmpty() && layout.size() <= 6) sound += " " + layout;
        badges << sound.left(20);
    }
    return badges;
}

QString primaryImageTag(const QJsonObject& object)
{
    const auto directTag = jsonStringAny(object, {
        QStringLiteral("PrimaryImageTag"),
        QStringLiteral("primaryImageTag"),
    });
    if (!directTag.isEmpty()) {
        return directTag;
    }

    const auto imageTags = object.value(QStringLiteral("ImageTags"))
                               .toObject(object.value(QStringLiteral("imageTags")).toObject());
    return jsonStringAny(imageTags, { QStringLiteral("Primary"), QStringLiteral("primary") });
}

QString imageUrlForItem(const QString& baseUrl, const QString& itemId, const QString& imageTag, const QString& token, int width)
{
    if (baseUrl.isEmpty() || itemId.isEmpty() || imageTag.isEmpty()) {
        return {};
    }

    auto normalizedBaseUrl = baseUrl.trimmed();
    while (normalizedBaseUrl.endsWith(QLatin1Char('/'))) {
        normalizedBaseUrl.chop(1);
    }
    auto url = QUrl(normalizedBaseUrl + QStringLiteral("/Items/%1/Images/Primary").arg(itemId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("maxWidth"), QString::number(width));
    query.addQueryItem(QStringLiteral("quality"), QStringLiteral("90"));
    if (!imageTag.isEmpty()) {
        query.addQueryItem(QStringLiteral("tag"), imageTag);
    }
    if (!token.isEmpty()) {
        query.addQueryItem(QStringLiteral("api_key"), token);
    }
    url.setQuery(query);
    return url.toString();
}

std::vector<MediaPerson> peopleListFromArray(const QJsonArray& array, const QString& baseUrl, const QString& token)
{
    std::vector<MediaPerson> people;
    people.reserve(static_cast<size_t>(array.size()));
    for (const auto& value : array) {
        if (!value.isObject()) {
            continue;
        }
        const auto object = value.toObject();
        MediaPerson person;
        person.id = jsonStringAny(object, { QStringLiteral("Id"), QStringLiteral("id") });
        person.name = jsonStringAny(object, { QStringLiteral("Name"), QStringLiteral("name") });
        person.role = jsonStringAny(object, { QStringLiteral("Role"), QStringLiteral("role") });
        person.type = jsonStringAny(object, { QStringLiteral("Type"), QStringLiteral("type") });
        person.imageTag = primaryImageTag(object);
        person.imageUrl = imageUrlForItem(baseUrl, person.id, person.imageTag, token, 320);
        if (person.name.isEmpty()) {
            continue;
        }
        people.push_back(std::move(person));
    }
    return people;
}

QString peopleTextFromList(const std::vector<MediaPerson>& people)
{
    QStringList values;
    for (const auto& person : people) {
        values.push_back(person.role.isEmpty() ? person.name : QStringLiteral("%1 as %2").arg(person.name, person.role));
    }
    return values.join(QStringLiteral(", "));
}

QString runtimeFromTicks(qint64 ticks)
{
    if (ticks <= 0) {
        return {};
    }
    const auto minutes = ticks / 10'000'000 / 60;
    if (minutes <= 0) {
        return {};
    }
    return QStringLiteral("%1 min").arg(minutes);
}

std::pair<QString, QJsonArray> backdropImageSource(const QJsonObject& object)
{
    const auto itemId = jsonStringAny(object, { QStringLiteral("Id"), QStringLiteral("id") });
    const auto itemType = jsonStringAny(object, { QStringLiteral("Type"), QStringLiteral("type") });
    const auto directTags = object.value(QStringLiteral("BackdropImageTags"))
                                .toArray(object.value(QStringLiteral("backdropImageTags")).toArray());
    const auto parentItemId = jsonStringAny(object, {
        QStringLiteral("ParentBackdropItemId"),
        QStringLiteral("parentBackdropItemId"),
    });
    const auto parentTags = object.value(QStringLiteral("ParentBackdropImageTags"))
                                .toArray(object.value(QStringLiteral("parentBackdropImageTags")).toArray());

    if (itemType.compare(QStringLiteral("Episode"), Qt::CaseInsensitive) == 0
        && !parentItemId.isEmpty() && !parentTags.isEmpty()) {
        return { parentItemId, parentTags };
    }
    if (!itemId.isEmpty() && !directTags.isEmpty()) {
        return { itemId, directTags };
    }
    return { parentItemId, parentTags };
}

std::pair<QString, QString> logoImageSource(const QJsonObject& object)
{
    const auto imageTags = object.value(QStringLiteral("ImageTags"))
                               .toObject(object.value(QStringLiteral("imageTags")).toObject());
    const auto directLogoTag = jsonStringAny(imageTags, { QStringLiteral("Logo"), QStringLiteral("logo") });
    if (!directLogoTag.isEmpty()) {
        return {
            jsonStringAny(object, { QStringLiteral("Id"), QStringLiteral("id") }),
            directLogoTag,
        };
    }

    return {
        jsonStringAny(object, { QStringLiteral("ParentLogoItemId"), QStringLiteral("parentLogoItemId") }),
        jsonStringAny(object, { QStringLiteral("ParentLogoImageTag"), QStringLiteral("parentLogoImageTag") }),
    };
}

NetworkError parseError(const QString& message)
{
    return {
        .kind = NetworkErrorKind::Parse,
        .message = message,
    };
}

std::expected<QJsonObject, NetworkError> parseObject(const QByteArray& body)
{
    QJsonParseError parseErrorInfo;
    const auto document = QJsonDocument::fromJson(body, &parseErrorInfo);
    if (parseErrorInfo.error != QJsonParseError::NoError || !document.isObject()) {
        return std::unexpected(parseError(QStringLiteral("Invalid JSON response")));
    }
    return document.object();
}

struct PlaybackInfoDetails {
    QString mediaSourceId;
    QString playSessionId;
    int subtitleStreamIndex { -1 };
};

struct SubtitleStreamDetails {
    int index { -1 };
    bool isDefault { false };
    bool isForced { false };
};

int selectSubtitleStream(const QJsonObject& mediaSource)
{
    const auto serverDefaultIndex = jsonIntAny(
        mediaSource,
        { QStringLiteral("DefaultSubtitleStreamIndex"), QStringLiteral("defaultSubtitleStreamIndex") },
        -1);
    const auto streams = mediaSource.value(QStringLiteral("MediaStreams"))
                             .toArray(mediaSource.value(QStringLiteral("mediaStreams")).toArray());

    std::vector<SubtitleStreamDetails> subtitles;
    subtitles.reserve(static_cast<size_t>(streams.size()));
    for (const auto& value : streams) {
        if (!value.isObject()) {
            continue;
        }
        const auto stream = value.toObject();
        const auto type = jsonStringAny(stream, { QStringLiteral("Type"), QStringLiteral("type") });
        const auto index = jsonIntAny(stream, { QStringLiteral("Index"), QStringLiteral("index") }, -1);
        const auto isExternal = jsonBoolAny(
            stream,
            { QStringLiteral("IsExternal"), QStringLiteral("isExternal") });
        if (type.compare(QStringLiteral("Subtitle"), Qt::CaseInsensitive) != 0 || index < 0 || isExternal) {
            continue;
        }
        subtitles.push_back(SubtitleStreamDetails {
            .index = index,
            .isDefault = jsonBoolAny(stream, { QStringLiteral("IsDefault"), QStringLiteral("isDefault") }),
            .isForced = jsonBoolAny(stream, { QStringLiteral("IsForced"), QStringLiteral("isForced") }),
        });
    }

    const auto selectedByServer = std::ranges::find(subtitles, serverDefaultIndex, &SubtitleStreamDetails::index);
    if (selectedByServer != subtitles.end() && !selectedByServer->isForced) {
        return selectedByServer->index;
    }

    const auto fullDefault = std::ranges::find_if(subtitles, [](const SubtitleStreamDetails& subtitle) {
        return subtitle.isDefault && !subtitle.isForced;
    });
    if (fullDefault != subtitles.end()) {
        return fullDefault->index;
    }
    return selectedByServer != subtitles.end() ? selectedByServer->index : -1;
}

std::expected<PlaybackInfoDetails, NetworkError> parsePlaybackInfo(const QByteArray& body)
{
    const auto root = parseObject(body);
    if (!root) {
        return std::unexpected(root.error());
    }

    const auto playSessionId = jsonStringAny(*root, { QStringLiteral("PlaySessionId"), QStringLiteral("playSessionId") });
    const auto sources = root->value(QStringLiteral("MediaSources")).toArray(root->value(QStringLiteral("mediaSources")).toArray());
    if (sources.isEmpty() || !sources.first().isObject()) {
        return std::unexpected(parseError(QStringLiteral("Playback info did not include a media source")));
    }

    const auto source = sources.first().toObject();
    const auto mediaSourceId = jsonStringAny(source, { QStringLiteral("Id"), QStringLiteral("id") });
    if (mediaSourceId.isEmpty() || playSessionId.isEmpty()) {
        return std::unexpected(parseError(QStringLiteral("Playback info is missing MediaSourceId or PlaySessionId")));
    }

    return PlaybackInfoDetails {
        .mediaSourceId = mediaSourceId,
        .playSessionId = playSessionId,
        .subtitleStreamIndex = selectSubtitleStream(source),
    };
}
}

MediaServerClientBase::MediaServerClientBase(NetworkClient& networkClient, QObject* parent)
    : MediaServiceClient(parent)
    , m_networkClient(networkClient)
{
}

void MediaServerClientBase::fetchNextUp(const UserSession& session, const QString& seriesId,
                                        std::function<void(ItemResult)> callback)
{
    const bool emby = session.server.serviceType == ServiceType::Emby;
    auto url = makeUrl(session.server.baseUrl, QStringLiteral("/Shows/NextUp"));
    QUrlQuery query;
    query.addQueryItem("UserId", session.userId);
    query.addQueryItem("SeriesId", seriesId);
    query.addQueryItem("Limit", "1");
    query.addQueryItem("Fields", "ParentId,MediaStreams,Overview");
    query.addQueryItem("EnableUserData", "true");
    if (!emby) query.addQueryItem("enableResumable", "true");
    url.setQuery(query);
    const auto headers = authHeaders(emby ? "Emby" : "MediaBrowser", session.accessToken);
    m_networkClient.get(url, headers, session.server.trustSelfSignedCertificate,
        [guard = QPointer<MediaServerClientBase>(this), session, callback = std::move(callback)](NetworkResult result) {
            if (!guard) return;
            if (!result) return callback(std::unexpected(result.error()));
            callback(parseItems(result->body, session.server.baseUrl, session.accessToken));
        });
}

void MediaServerClientBase::setItemFlag(const UserSession& session, const QString& itemId, UserItemFlag flag,
                                        bool enabled, FlagCallback callback)
{
    static const QRegularExpression identifier(QStringLiteral("\\A[A-Za-z0-9_-]+\\z"));
    if (!identifier.match(itemId).hasMatch() || !identifier.match(session.userId).hasMatch())
        return callback(std::unexpected(parseError(QStringLiteral("Invalid media or user ID"))));

    const bool emby = session.server.serviceType == ServiceType::Emby;
    const auto collection = flag == UserItemFlag::Favorite ? QStringLiteral("FavoriteItems") : QStringLiteral("PlayedItems");
    const auto path = emby ? QStringLiteral("/Users/%1/%2/%3").arg(session.userId, collection, itemId)
                           : QStringLiteral("/User%1/%2").arg(collection, itemId);
    auto url = makeUrl(session.server.baseUrl, path);
    if (!emby) {
        QUrlQuery query;
        query.addQueryItem("userId", session.userId);
        url.setQuery(query);
    }
    const auto headers = authHeaders(emby ? "Emby" : "MediaBrowser", session.accessToken);
    auto complete = [guard = QPointer<MediaServerClientBase>(this), callback = std::move(callback), enabled, flag](NetworkResult result) {
        if (!guard) return;
        if (!result) return callback(std::unexpected(result.error()));
        if (result->body.trimmed().isEmpty()) return callback(enabled);
        const auto data = QJsonDocument::fromJson(result->body);
        if (!data.isObject()) return callback(std::unexpected(parseError(QStringLiteral("Invalid user data response"))));
        callback(flag == UserItemFlag::Favorite ? jsonBoolAny(data.object(), {"IsFavorite", "isFavorite"}, enabled)
                                              : jsonBoolAny(data.object(), {"Played", "played"}, enabled));
    };
    if (enabled)
        m_networkClient.postJson(url, headers, {}, session.server.trustSelfSignedCertificate, std::move(complete));
    else
        m_networkClient.deleteResource(url, headers, session.server.trustSelfSignedCertificate, std::move(complete));
}

QUrl MediaServerClientBase::makeUrl(const QString& baseUrl, const QString& path)
{
    const auto normalizedBaseUrl = normalizeBaseUrl(baseUrl);
    QUrl url(normalizedBaseUrl + path);
    return url;
}

QString MediaServerClientBase::normalizeBaseUrl(QString baseUrl)
{
    baseUrl = baseUrl.trimmed();
    while (baseUrl.endsWith(QLatin1Char('/'))) {
        baseUrl.chop(1);
    }
    return baseUrl;
}

MediaLibrary MediaServerClientBase::parseLibrary(const QJsonObject& object, const QString& baseUrl, const QString& token)
{
    MediaLibrary library;
    library.id = jsonStringAny(object, { QStringLiteral("Id"), QStringLiteral("id") });
    library.name = jsonStringAny(object, { QStringLiteral("Name"), QStringLiteral("name") });
    library.collectionType = jsonStringAny(object, { QStringLiteral("CollectionType"), QStringLiteral("collectionType") });
    library.itemType = collectionTypeLabel(library.collectionType, jsonStringAny(object, { QStringLiteral("Type"), QStringLiteral("type") }));
    library.imageTag = primaryImageTag(object);
    library.childCount = jsonIntAny(object, { QStringLiteral("ChildCount"), QStringLiteral("childCount") });
    library.imageUrl = primaryImageUrl(baseUrl, library.id, library.imageTag, token, 420);
    return library;
}

MediaItem MediaServerClientBase::parseItem(const QJsonObject& object, const QString& baseUrl, const QString& token)
{
    MediaItem item;
    item.id = jsonStringAny(object, { QStringLiteral("Id"), QStringLiteral("id") });
    item.parentId = jsonStringAny(object, { QStringLiteral("ParentId"), QStringLiteral("parentId") });
    item.name = jsonStringAny(object, { QStringLiteral("Name"), QStringLiteral("name") });
    item.itemType = jsonStringAny(object, { QStringLiteral("Type"), QStringLiteral("type") });
    item.folder = jsonBoolAny(object, { QStringLiteral("IsFolder"), QStringLiteral("isFolder") });
    item.productionYear = jsonStringAny(object, { QStringLiteral("ProductionYear"), QStringLiteral("productionYear") });
    item.originalTitle = jsonStringAny(object, {"OriginalTitle", "originalTitle"}).trimmed();
    const auto date = jsonStringAny(object, {"PremiereDate", "premiereDate"}).left(10);
    item.premiereDate = QDate::fromString(date, Qt::ISODate).toString(Qt::ISODate);
    item.productionLocations = stringListFromArray(object.value("ProductionLocations").toArray(object.value("productionLocations").toArray()));
    item.streams = mediaStreams(object);
    item.streamBadges = streamBadges(item.streams);
    item.episodeCount = jsonIntAny(object, {"RecursiveItemCount", "recursiveItemCount"}, -1);
    item.seriesId = jsonStringAny(object, { QStringLiteral("SeriesId"), QStringLiteral("seriesId") });
    if (item.seriesId.isEmpty() && item.itemType.compare(QStringLiteral("Series"), Qt::CaseInsensitive) == 0) {
        item.seriesId = item.id;
    }
    item.seriesName = jsonStringAny(object, { QStringLiteral("SeriesName"), QStringLiteral("seriesName") });
    item.seriesImageTag = jsonStringAny(object, { QStringLiteral("SeriesPrimaryImageTag"), QStringLiteral("seriesPrimaryImageTag") });
    item.childCount = jsonIntAny(object, { QStringLiteral("ChildCount"), QStringLiteral("childCount") });
    item.overview = jsonStringAny(object, { QStringLiteral("Overview"), QStringLiteral("overview") });
    item.imageTag = primaryImageTag(object);
    item.imageUrl = primaryImageUrl(baseUrl, item.id, item.imageTag, token, 460);
    item.seriesImageUrl = primaryImageUrl(baseUrl, item.seriesId, item.seriesImageTag, token, 460);
    const auto [logoItemId, logoTag] = logoImageSource(object);
    item.logoImageUrl = logoImageUrl(baseUrl, logoItemId, logoTag, token, 900);
    const auto [backdropItemId, backdropTags] = backdropImageSource(object);
    for (auto index = 0; index < backdropTags.size(); ++index) {
        const auto tag = backdropTags.at(index).toString();
        const auto url = backdropImageUrl(baseUrl, backdropItemId, tag, token, 1600, index);
        if (!url.isEmpty()) {
            item.backdropImageUrls.push_back(url);
        }
    }
    if (!item.backdropImageUrls.isEmpty()) {
        item.backdropImageUrl = item.backdropImageUrls.front();
    }
    const auto rating = jsonDoubleAny(object, { QStringLiteral("CommunityRating"), QStringLiteral("communityRating") });
    if (rating > 0) {
        item.communityRating = QString::number(rating, 'f', 1);
    }
    item.officialRating = jsonStringAny(object, { QStringLiteral("OfficialRating"), QStringLiteral("officialRating") });
    item.runTimeTicks = jsonInt64Any(object, { QStringLiteral("RunTimeTicks"), QStringLiteral("runTimeTicks") });
    item.runTime = runtimeFromTicks(item.runTimeTicks);
    item.genres = stringListFromArray(object.value(QStringLiteral("Genres")).toArray(object.value(QStringLiteral("genres")).toArray()));
    item.peopleList = peopleListFromArray(object.value(QStringLiteral("People")).toArray(object.value(QStringLiteral("people")).toArray()), baseUrl, token);
    item.people = peopleTextFromList(item.peopleList);
    item.seasonName = jsonStringAny(object, { QStringLiteral("SeasonName"), QStringLiteral("seasonName") });
    const auto indexNumber = jsonIntAny(object, { QStringLiteral("IndexNumber"), QStringLiteral("indexNumber") }, -1);
    const auto parentIndexNumber = jsonIntAny(object, { QStringLiteral("ParentIndexNumber"), QStringLiteral("parentIndexNumber") }, -1);
    item.indexNumber = indexNumber >= 0 ? QString::number(indexNumber) : QString {};
    item.parentIndexNumber = parentIndexNumber >= 0 ? QString::number(parentIndexNumber) : QString {};

    const auto userData = object.value(QStringLiteral("UserData")).toObject();
    const auto lowerUserData = object.value(QStringLiteral("userData")).toObject();
    const auto effectiveUserData = userData.isEmpty() ? lowerUserData : userData;
    item.favorite = jsonBoolAny(effectiveUserData, {"IsFavorite", "isFavorite"});
    item.unplayedCount = jsonIntAny(effectiveUserData, {"UnplayedItemCount", "unplayedItemCount"}, -1);
    item.played = jsonBoolAny(effectiveUserData, { QStringLiteral("Played"), QStringLiteral("played") });
    item.playbackPositionTicks = jsonInt64Any(effectiveUserData,
                                              { QStringLiteral("PlaybackPositionTicks"), QStringLiteral("playbackPositionTicks") });
    item.playedPercentage = jsonDoubleAny(effectiveUserData,
                                          { QStringLiteral("PlayedPercentage"), QStringLiteral("playedPercentage") });
    return item;
}

LibraryResult MediaServerClientBase::parseLibraries(const QByteArray& body, const QString& baseUrl, const QString& token)
{
    QJsonParseError jsonError;
    const auto document = QJsonDocument::fromJson(body, &jsonError);
    if (jsonError.error != QJsonParseError::NoError || !document.isObject())
        return std::unexpected(parseError(QStringLiteral("Invalid JSON list response")));
    const auto root = document.object();
    const auto value = root.contains(QStringLiteral("Items"))
        ? root.value(QStringLiteral("Items")) : root.value(QStringLiteral("items"));
    if (!value.isArray()) return std::unexpected(parseError(QStringLiteral("Missing Items array in list response")));
    const auto items = value.toArray();

    std::vector<MediaLibrary> libraries;
    libraries.reserve(static_cast<size_t>(items.size()));
    for (const auto& value : items) {
        if (!value.isObject()) return std::unexpected(parseError(QStringLiteral("Invalid library list entry")));
        if (value.isObject()) {
            libraries.push_back(parseLibrary(value.toObject(), baseUrl, token));
        }
    }
    return libraries;
}

ItemResult MediaServerClientBase::parseItems(const QByteArray& body, const QString& baseUrl, const QString& token)
{
    QJsonParseError jsonError;
    const auto document = QJsonDocument::fromJson(body, &jsonError);
    if (jsonError.error != QJsonParseError::NoError || !document.isObject())
        return std::unexpected(parseError(QStringLiteral("Invalid JSON list response")));
    const auto root = document.object();
    const auto value = root.contains(QStringLiteral("Items"))
        ? root.value(QStringLiteral("Items")) : root.value(QStringLiteral("items"));
    if (!value.isArray()) return std::unexpected(parseError(QStringLiteral("Missing Items array in list response")));
    const auto items = value.toArray();

    std::vector<MediaItem> mediaItems;
    mediaItems.reserve(static_cast<size_t>(items.size()));
    for (const auto& value : items) {
        if (!value.isObject()) return std::unexpected(parseError(QStringLiteral("Invalid media list entry")));
        if (value.isObject()) {
            mediaItems.push_back(parseItem(value.toObject(), baseUrl, token));
        }
    }
    return mediaItems;
}

void MediaServerClientBase::parseLibrariesAsync(QByteArray body,
                                                QString baseUrl,
                                                QString token,
                                                std::function<void(LibraryResult)> callback)
{
    auto* watcher = new QFutureWatcher<LibraryResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, watcher,
            [watcher, callback = std::move(callback)]() mutable {
                auto result = watcher->result();
                watcher->setParent(QCoreApplication::instance());
                watcher->deleteLater();
                callback(std::move(result));
            });
    watcher->setFuture(QtConcurrent::run(
        [body = std::move(body), baseUrl = std::move(baseUrl), token = std::move(token)]() {
            return parseLibraries(body, baseUrl, token);
        }));
}

void MediaServerClientBase::parseItemsAsync(QByteArray body,
                                            QString baseUrl,
                                            QString token,
                                            std::function<void(ItemResult)> callback)
{
    auto* watcher = new QFutureWatcher<ItemResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, watcher,
            [watcher, callback = std::move(callback)]() mutable {
                auto result = watcher->result();
                watcher->setParent(QCoreApplication::instance());
                watcher->deleteLater();
                callback(std::move(result));
            });
    watcher->setFuture(QtConcurrent::run(
        [body = std::move(body), baseUrl = std::move(baseUrl), token = std::move(token)]() {
            return parseItems(body, baseUrl, token);
        }));
}

std::expected<MediaItem, NetworkError> MediaServerClientBase::parseItemDetails(const QByteArray& body, const QString& baseUrl, const QString& token)
{
    QJsonParseError parseErrorInfo;
    const auto document = QJsonDocument::fromJson(body, &parseErrorInfo);
    if (parseErrorInfo.error != QJsonParseError::NoError || !document.isObject()) {
        return std::unexpected(parseError(QStringLiteral("Invalid JSON response")));
    }
    return parseItem(document.object(), baseUrl, token);
}

QString MediaServerClientBase::primaryImageUrl(const QString& baseUrl,
                                               const QString& itemId,
                                               const QString& imageTag,
                                               const QString& token,
                                               int width)
{
    if (baseUrl.isEmpty() || itemId.isEmpty() || imageTag.isEmpty()) {
        return {};
    }

    auto url = makeUrl(baseUrl, QStringLiteral("/Items/%1/Images/Primary").arg(itemId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("maxWidth"), QString::number(width));
    query.addQueryItem(QStringLiteral("quality"), QStringLiteral("90"));
    if (!imageTag.isEmpty()) {
        query.addQueryItem(QStringLiteral("tag"), imageTag);
    }
    if (!token.isEmpty()) {
        query.addQueryItem(QStringLiteral("api_key"), token);
    }
    url.setQuery(query);
    return url.toString();
}

QString MediaServerClientBase::logoImageUrl(const QString& baseUrl,
                                            const QString& itemId,
                                            const QString& imageTag,
                                            const QString& token,
                                            int width)
{
    if (baseUrl.isEmpty() || itemId.isEmpty() || imageTag.isEmpty()) {
        return {};
    }

    auto url = makeUrl(baseUrl, QStringLiteral("/Items/%1/Images/Logo").arg(itemId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("maxWidth"), QString::number(width));
    query.addQueryItem(QStringLiteral("quality"), QStringLiteral("90"));
    query.addQueryItem(QStringLiteral("tag"), imageTag);
    if (!token.isEmpty()) {
        query.addQueryItem(QStringLiteral("api_key"), token);
    }
    url.setQuery(query);
    return url.toString();
}

QString MediaServerClientBase::backdropImageUrl(const QString& baseUrl,
                                                const QString& itemId,
                                                const QString& imageTag,
                                                const QString& token,
                                                int width,
                                                int index)
{
    if (baseUrl.isEmpty() || itemId.isEmpty() || imageTag.isEmpty() || index < 0) {
        return {};
    }

    auto url = makeUrl(baseUrl, QStringLiteral("/Items/%1/Images/Backdrop/%2").arg(itemId).arg(index));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("maxWidth"), QString::number(width));
    query.addQueryItem(QStringLiteral("quality"), QStringLiteral("90"));
    query.addQueryItem(QStringLiteral("tag"), imageTag);
    if (!token.isEmpty()) {
        query.addQueryItem(QStringLiteral("api_key"), token);
    }
    url.setQuery(query);
    return url.toString();
}

PlaybackUrlResult MediaServerClientBase::streamUrl(const UserSession& session,
                                                   const MediaItem& item,
                                                   const QString& mediaSourceId,
                                                   const QString& playSessionId,
                                                   int subtitleStreamIndex)
{
    if (session.server.baseUrl.isEmpty() ||
        item.id.isEmpty() ||
        session.accessToken.isEmpty() ||
        mediaSourceId.isEmpty() ||
        playSessionId.isEmpty()) {
        return std::unexpected(NetworkError {
            .kind = NetworkErrorKind::InvalidUrl,
            .message = QStringLiteral("Playback URL cannot be created from the current session"),
        });
    }

    auto url = makeUrl(session.server.baseUrl, QStringLiteral("/Videos/%1/stream").arg(item.id));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("static"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("MediaSourceId"), mediaSourceId);
    query.addQueryItem(QStringLiteral("PlaySessionId"), playSessionId);
    query.addQueryItem(QStringLiteral("api_key"), session.accessToken);
    url.setQuery(query);
    return PlaybackRequest {
        .url = url,
        .startSeconds = item.playbackPositionTicks > 0 ? static_cast<double>(item.playbackPositionTicks) / 10'000'000.0 : 0.0,
        .mediaSourceId = mediaSourceId,
        .playSessionId = playSessionId,
        .subtitleStreamIndex = subtitleStreamIndex,
    };
}

void MediaServerClientBase::fetchPlaybackUrlWithScheme(const QString& authScheme,
                                                       const UserSession& session,
                                                       const MediaItem& item,
                                                       PlaybackUrlCallback callback)
{
    if (session.server.baseUrl.isEmpty() || item.id.isEmpty() || session.accessToken.isEmpty()) {
        callback(std::unexpected(NetworkError {
            .kind = NetworkErrorKind::InvalidUrl,
            .message = QStringLiteral("Playback URL cannot be created from the current session"),
        }));
        return;
    }

    auto url = makeUrl(session.server.baseUrl, QStringLiteral("/Items/%1/PlaybackInfo").arg(item.id));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("UserId"), session.userId);
    // GET PlaybackInfo accepts UserId. Opening live sources is a separate POST
    // lifecycle; this direct-play path does not request an automatic open.
    url.setQuery(query);

    const auto headers = authHeaders(authScheme, session.accessToken);
    m_networkClient.get(url, headers, session.server.trustSelfSignedCertificate, [session, item, callback = std::move(callback)](NetworkResult result) mutable {
        if (!result) {
            callback(std::unexpected(result.error()));
            return;
        }

        const auto playbackInfo = parsePlaybackInfo(result->body);
        if (!playbackInfo) {
            callback(std::unexpected(playbackInfo.error()));
            return;
        }

        callback(streamUrl(session,
                           item,
                           playbackInfo->mediaSourceId,
                           playbackInfo->playSessionId,
                           playbackInfo->subtitleStreamIndex));
    });
}

void MediaServerClientBase::postPlaybackReport(const QString& authScheme,
                                               const UserSession& session,
                                               const QString& path,
                                               const PlaybackReport& report)
{
    if (session.server.baseUrl.isEmpty() || session.accessToken.isEmpty() || report.itemId.isEmpty()) {
        return;
    }

    const QJsonObject body {
        { QStringLiteral("ItemId"), report.itemId },
        { QStringLiteral("MediaSourceId"), report.mediaSourceId },
        { QStringLiteral("PlaySessionId"), report.playSessionId },
        { QStringLiteral("CanSeek"), true },
        { QStringLiteral("PlayMethod"), QStringLiteral("DirectPlay") },
        { QStringLiteral("PositionTicks"), static_cast<double>(std::max<qint64>(0, report.positionTicks)) },
        { QStringLiteral("IsPaused"), report.paused },
    };

    const auto url = makeUrl(session.server.baseUrl, path);
    const auto headers = authHeaders(authScheme, session.accessToken);
    m_networkClient.postJson(url, headers, body, session.server.trustSelfSignedCertificate, [](NetworkResult) {});
}

QHash<QByteArray, QByteArray> MediaServerClientBase::authHeaders(const QString& scheme, const QString& token)
{
    QHash<QByteArray, QByteArray> headers;
    auto auth = QStringLiteral("%1 Client=\"vibePlayerQT\", Device=\"Desktop\", DeviceId=\"vibe-player-qt-desktop\", Version=\"0.1.0\"")
                    .arg(scheme);
    if (!token.isEmpty()) {
        auth += QStringLiteral(", Token=\"%1\"").arg(token);
    }
    headers.insert("Authorization", auth.toUtf8());
    if (!token.isEmpty()) {
        headers.insert("X-Emby-Token", token.toUtf8());
    }
    return headers;
}
