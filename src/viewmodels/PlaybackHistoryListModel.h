#pragma once

#include "models/PlaybackHistoryItem.h"

#include <QAbstractListModel>
#include <QSet>

#include <vector>

class PlaybackHistoryListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)

public:
    enum Role {
        RecordIdRole = Qt::UserRole + 1,
        SourceTypeRole,
        ServiceNameRole,
        TitleRole,
        SubtitleRole,
        DisplayTargetRole,
        PlayedDateRole,
        PlayedTimeRole,
        PositionSecondsRole,
        DurationSecondsRole,
        ProgressRole,
        CompletedRole,
        PrivacyModeRole,
        AvailableRole,
        MarkedRole,
    };

    explicit PlaybackHistoryListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    int count() const;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setItems(std::vector<PlaybackHistoryItem> items);
    void reconcileAfterDeletion(std::vector<PlaybackHistoryItem> items);
    void appendItems(std::vector<PlaybackHistoryItem> items);
    void clear();
    const PlaybackHistoryItem* itemById(const QString& recordId) const;
    int selectedCount() const { return static_cast<int>(m_selected.size()); }
    Q_INVOKABLE void toggleSelection(int row);
    Q_INVOKABLE void selectLoaded(bool selected);
    std::vector<PlaybackHistoryItem> selectedItems() const;
    QSet<QString> selectedIds() const { return m_selected; }

signals:
    void countChanged();
    void selectionChanged();

private:
    std::vector<PlaybackHistoryItem> m_items;
    QSet<QString> m_selected;
};
