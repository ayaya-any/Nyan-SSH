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

    void setEntries(QVector<SftpEntry> entries);
    void setShowHidden(bool show);
    int entryCount() const { return m_items.size(); }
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
    struct DisplayEntry {
        SftpEntry entry;
        QString iconKind;
        QString sizeText;
        QString modifiedText;
        QString permissionText;
    };

    static DisplayEntry makeDisplayEntry(SftpEntry entry);
    void rebuild();

    QVector<DisplayEntry> m_items;
    QVector<int> m_visibleRows;
    mutable QHash<QString, QIcon> m_iconCache;
    bool m_showHidden = false;
    int m_sortColumn = NameColumn;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};

} // namespace nyan::ui
