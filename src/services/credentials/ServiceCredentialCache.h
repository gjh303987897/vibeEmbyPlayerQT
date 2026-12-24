#pragma once

#include "models/ServerConfig.h"

#include <QByteArray>
#include <QCache>

class ServiceCredentialCache final {
public:
    struct Credential {
        QString value;
        QString reference;
    };

    Credential lookup(const ServerConfig& server) const
    {
        const auto* entry = m_entries.object(server.id);
        if (!entry || !server.autoLogin || entry->server.serviceType != server.serviceType
            || entry->server.baseUrl != server.baseUrl || entry->server.username != server.username
            || entry->server.trustSelfSignedCertificate != server.trustSelfSignedCertificate
            || entry->server.privateMode != server.privateMode) {
            return {};
        }
        return {QString::fromUtf8(entry->bytes), entry->reference};
    }

    void remember(const ServerConfig& server, const QString& value, const QString& reference = {})
    {
#ifdef Q_OS_MACOS
        if (server.autoLogin && !server.id.isEmpty() && !value.isEmpty()) {
            m_entries.insert(server.id, new Entry{server, value.toUtf8(), reference});
        }
#else
        Q_UNUSED(server)
        Q_UNUSED(value)
        Q_UNUSED(reference)
#endif
    }

    void forget(const QString& id) { m_entries.remove(id); }
    void clear() { m_entries.clear(); }

private:
    struct Entry {
        ServerConfig server;
        QByteArray bytes;
        QString reference;
        ~Entry() { bytes.fill('\0'); }
    };
    QCache<QString, Entry> m_entries{32};
};
