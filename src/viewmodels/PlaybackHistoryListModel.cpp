#include "viewmodels/PlaybackHistoryListModel.h"

#include <algorithm>
#include <ranges>

PlaybackHistoryListModel::PlaybackHistoryListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int PlaybackHistoryListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

int PlaybackHistoryListModel::count() const
{
    return rowCount();
}

QVariant PlaybackHistoryListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }

    const auto& item = m_items[static_cast<size_t>(index.row())];
    switch (role) {
    case RecordIdRole:
        return item.id;
    case SourceTypeRole:
        return playbackHistorySourceToString(item.source);
    case ServiceNameRole:
        return item.serviceName;
    case TitleRole:
        return item.title;
    case SubtitleRole:
        return item.subtitle;
    case DisplayTargetRole:
        return item.displayTarget;
    case PlayedDateRole:
        return item.playedDate.toString(Qt::ISODate);
    case PlayedTimeRole:
        return item.playedAt.toLocalTime().time().toString(QStringLiteral("HH:mm"));
    case PositionSecondsRole:
        return QVariant::fromValue(item.positionSeconds);
    case DurationSecondsRole:
        return QVariant::fromValue(item.durationSeconds);
    case ProgressRole:
        return item.durationSeconds > 0
            ? std::clamp(static_cast<double>(item.positionSeconds) / static_cast<double>(item.durationSeconds), 0.0, 1.0)
            : 0.0;
    case CompletedRole:
        return item.completed;
    case PrivacyModeRole:
        return item.privacyMode;
    case AvailableRole:
        return item.available;
    case MarkedRole:
        return m_selected.contains(item.id);
    default:
        return {};
    }
}

QHash<int, QByteArray> PlaybackHistoryListModel::roleNames() const
{
    return {
        { RecordIdRole, "recordId" },
        { SourceTypeRole, "sourceType" },
        { ServiceNameRole, "serviceName" },
        { TitleRole, "title" },
        { SubtitleRole, "subtitle" },
        { DisplayTargetRole, "displayTarget" },
        { PlayedDateRole, "playedDate" },
        { PlayedTimeRole, "playedTime" },
        { PositionSecondsRole, "positionSeconds" },
        { DurationSecondsRole, "durationSeconds" },
        { ProgressRole, "progress" },
        { CompletedRole, "completed" },
        { PrivacyModeRole, "privacyMode" },
        { AvailableRole, "available" },
        { MarkedRole, "marked" },
    };
}

void PlaybackHistoryListModel::setItems(std::vector<PlaybackHistoryItem> items)
{
    beginResetModel();
    m_selected.clear();
    m_items = std::move(items);
    endResetModel();
    emit selectionChanged();
    emit countChanged();
}

void PlaybackHistoryListModel::reconcileAfterDeletion(std::vector<PlaybackHistoryItem> items)
{
    selectLoaded(false);
    QSet<QString> remaining;
    for (const auto& item : items) remaining.insert(item.id);
    for (int end = count(); end > 0;) {
        if (remaining.contains(m_items[end - 1].id)) {
            --end;
            continue;
        }
        int first = end - 1;
        while (first > 0 && !remaining.contains(m_items[first - 1].id)) --first;
        beginRemoveRows({}, first, end - 1);
        m_items.erase(m_items.begin() + first, m_items.begin() + end);
        endRemoveRows();
        emit countChanged();
        end = first;
    }
    // Another writer can reorder the snapshot while the deletion is in flight.
    const auto survivors = count();
    if (survivors > std::ssize(items) || !std::equal(m_items.begin(), m_items.end(), items.begin(),
            [](const auto& a, const auto& b) { return a.id == b.id; })) {
        setItems(std::move(items));
        return;
    }
    std::move(items.begin(), items.begin() + survivors, m_items.begin());
    if (survivors) emit dataChanged(index(0), index(survivors - 1));
    items.erase(items.begin(), items.begin() + survivors);
    appendItems(std::move(items));
}

void PlaybackHistoryListModel::toggleSelection(int row)
{
    if (row < 0 || row >= count()) return;
    const auto& id = m_items[static_cast<size_t>(row)].id;
    if (!m_selected.remove(id)) m_selected.insert(id);
    emit dataChanged(index(row), index(row), {MarkedRole});
    emit selectionChanged();
}

void PlaybackHistoryListModel::selectLoaded(bool selected)
{
    if (selectedCount() == (selected ? count() : 0)) return;
    m_selected.clear();
    if (selected) {
        for (const auto& item : m_items) m_selected.insert(item.id);
    }
    if (count() > 0) emit dataChanged(index(0), index(count() - 1), {MarkedRole});
    emit selectionChanged();
}

std::vector<PlaybackHistoryItem> PlaybackHistoryListModel::selectedItems() const
{
    std::vector<PlaybackHistoryItem> items;
    items.reserve(m_selected.size());
    for (const auto& item : m_items) {
        if (m_selected.contains(item.id)) items.push_back(item);
    }
    return items;
}

void PlaybackHistoryListModel::appendItems(std::vector<PlaybackHistoryItem> items)
{
    if (items.empty()) {
        return;
    }
    const auto first = rowCount();
    const auto last = first + static_cast<int>(items.size()) - 1;
    beginInsertRows({}, first, last);
    std::ranges::move(items, std::back_inserter(m_items));
    endInsertRows();
    emit countChanged();
}

void PlaybackHistoryListModel::clear()
{
    setItems({});
}

const PlaybackHistoryItem* PlaybackHistoryListModel::itemById(const QString& recordId) const
{
    const auto item = std::ranges::find(m_items, recordId, &PlaybackHistoryItem::id);
    return item == m_items.cend() ? nullptr : &*item;
}
