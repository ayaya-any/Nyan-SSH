#pragma once

#include "core/SftpTypes.h"

#include <QAbstractTableModel>
#include <QHash>
#include <QIcon>
#include <QVector>

namespace nyan::ui {

class RemoteFileModel : public QAbstractTableModel {
public:
    enum Column {
        NameColumn,
        SizeColumn,
        ModifiedColumn,
        PermissionColumn,
        ColumnCount,
    };

    explicit RemoteFileModel(QObject *parent = nullptr);

    void setEntries(QVector<SftpEntry> entries, bool alreadySorted = false);
    void setEntries(SftpEntryListPtr entries, bool alreadySorted = false);
    void setShowHidden(bool show);
    int entryCount() const;
    SftpEntry entryAt(int row) const;
    bool containsName(const QString &name) const;
    static QString iconKindForName(const QString &name);
    static QString iconKindForEntry(const SftpEntry &entry);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

private:
    struct DisplayCache {
        bool initialized = false;
        QString iconKind;
        QString sizeText;
        QString modifiedText;
        QString permissionText;
    };

    static void fillDisplayCache(DisplayCache &cache, const SftpEntry &entry);
    void rebuild();

    SftpEntryListPtr m_entries;
    QVector<int> m_visibleRows;
    QVector<quint32> m_permissionKeys;
    QVector<QString> m_nameKeys;
    mutable QHash<int, DisplayCache> m_displayCache;
    mutable QHash<QString, QIcon> m_iconCache;
    bool m_entriesSorted = false;
    bool m_showHidden = false;
    int m_sortColumn = NameColumn;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};

} // namespace nyan::ui
