#pragma once

#include "models/MediaPerson.h"

#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

struct MediaStreamInfo {
    bool video {};
    bool isDefault {};
    QString displayTitle;
    QString title;
    QString codec;
    QString profile;
    qint64 bitRate {};
    int bitDepth {};
    int width {};
    int height {};
    double frameRate {};
    QString range;
    double level {};
    QString aspectRatio;
    std::optional<bool> interlaced;
    QString primaries;
    QString colorSpace;
    QString transfer;
    QString pixelFormat;
    QString language;
    QString layout;
    int channels {};
    int sampleRate {};
    std::optional<bool> external;
};

struct MediaItem {
    QString id;
    QString parentId;
    QString name;
    QString itemType;
    QString productionYear;
    QString originalTitle;
    QString premiereDate;
    QString productionLocations;
    QStringList streamBadges;
    QList<MediaStreamInfo> streams;
    int episodeCount { -1 };
    int unplayedCount { -1 };
    bool favorite { false };
    QString seriesId;
    QString seriesName;
    QString seriesImageTag;
    QString seriesImageUrl;
    int childCount { 0 };
    QString overview;
    QString imageTag;
    QString imageUrl;
    QString logoImageUrl;
    QString backdropImageUrl;
    QStringList backdropImageUrls;
    QString communityRating;
    QString officialRating;
    QString runTime;
    qint64 runTimeTicks { 0 };
    QString genres;
    QString people;
    std::vector<MediaPerson> peopleList;
    QString seasonName;
    QString indexNumber;
    QString parentIndexNumber;
    qint64 playbackPositionTicks { 0 };
    double playedPercentage { 0.0 };
    bool played { false };
    bool folder { false };
};
