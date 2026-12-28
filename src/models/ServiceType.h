#pragma once

#include <QString>

enum class ServiceType {
    Emby,
    Jellyfin,
    IPTV,
    WebDAV,
    SMB,
    Link,
    Navidrome,
    Local,
};

inline QString serviceTypeToString(ServiceType type)
{
    switch (type) {
    case ServiceType::Local:
        return QStringLiteral("Local");
    case ServiceType::Navidrome:
        return QStringLiteral("Navidrome");
    case ServiceType::Emby:
        return QStringLiteral("Emby");
    case ServiceType::Jellyfin:
        return QStringLiteral("Jellyfin");
    case ServiceType::IPTV:
        return QStringLiteral("IPTV");
    case ServiceType::WebDAV:
        return QStringLiteral("WebDAV");
    case ServiceType::Link:
        return QStringLiteral("Link");
    case ServiceType::SMB:
        return QStringLiteral("SMB");
    }
    return QStringLiteral("Emby");
}

inline ServiceType serviceTypeFromString(const QString& value)
{
    if (value.compare(QStringLiteral("Local"), Qt::CaseInsensitive) == 0) return ServiceType::Local;
    if (value.compare(QStringLiteral("Navidrome"), Qt::CaseInsensitive) == 0) return ServiceType::Navidrome;
    if (value.compare(QStringLiteral("SMB"),Qt::CaseInsensitive) == 0) return ServiceType::SMB;
    if (value.compare(QStringLiteral("Jellyfin"), Qt::CaseInsensitive) == 0) {
        return ServiceType::Jellyfin;
    }
    if (value.compare(QStringLiteral("IPTV"), Qt::CaseInsensitive) == 0) {
        return ServiceType::IPTV;
    }
    if (value.compare(QStringLiteral("WebDAV"), Qt::CaseInsensitive) == 0) {
        return ServiceType::WebDAV;
    }
    if (value.compare(QStringLiteral("Link"), Qt::CaseInsensitive) == 0) {
        return ServiceType::Link;
    }
    return ServiceType::Emby;
}
