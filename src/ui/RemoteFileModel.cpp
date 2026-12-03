#include "ui/RemoteFileModel.h"

#include "ui/Icons.h"
#include "ui/Theme.h"
#include <libssh2_sftp.h>

#include <QSet>
#include <QStringList>

#include <algorithm>
#include <utility>

namespace nyan::ui {
namespace {

const QSet<QString> &imageSuffixes()
{
    static const QSet<QString> suffixes = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("gif"), QStringLiteral("webp"), QStringLiteral("svg"),
        QStringLiteral("bmp"), QStringLiteral("ico"),
    };
    return suffixes;
}

const QSet<QString> &textSuffixes()
{
    static const QSet<QString> suffixes = {
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("log"),
        QStringLiteral("json"), QStringLiteral("yaml"), QStringLiteral("yml"),
        QStringLiteral("ini"), QStringLiteral("cfg"), QStringLiteral("conf"),
        QStringLiteral("xml"), QStringLiteral("html"), QStringLiteral("css"),
        QStringLiteral("js"), QStringLiteral("ts"), QStringLiteral("cpp"),
        QStringLiteral("cc"), QStringLiteral("c"), QStringLiteral("h"),
        QStringLiteral("hpp"), QStringLiteral("py"), QStringLiteral("rs"),
        QStringLiteral("go"), QStringLiteral("java"), QStringLiteral("sh"),
    };
    return suffixes;
}

quint32 permissionSortKey(const SftpEntry &entry)
{
    quint32 key = entry.isDirectory ? 1u : (entry.isSymlink ? 2u : 0u);
    static constexpr quint32 masks[] = {
        LIBSSH2_SFTP_S_IRUSR, LIBSSH2_SFTP_S_IWUSR, LIBSSH2_SFTP_S_IXUSR,
        LIBSSH2_SFTP_S_IRGRP, LIBSSH2_SFTP_S_IWGRP, LIBSSH2_SFTP_S_IXGRP,
        LIBSSH2_SFTP_S_IROTH, LIBSSH2_SFTP_S_IWOTH, LIBSSH2_SFTP_S_IXOTH,
    };
    for (quint32 mask : masks)
        key = (key << 1) | ((entry.mode & mask) ? 1u : 0u);
    return key;
}


} // namespace

RemoteFileModel::RemoteFileModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

QString RemoteFileModel::iconKindForName(const QString &name)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == name.size() - 1)
        return QStringLiteral("file");
    const QString suffix = name.mid(dot + 1).toLower();
    if (imageSuffixes().contains(suffix))
        return QStringLiteral("image");
    if (textSuffixes().contains(suffix))
        return QStringLiteral("file-text");
    return QStringLiteral("file");
}

QString RemoteFileModel::iconKindForEntry(const SftpEntry &entry)
{
    if (entry.isDirectory)
        return QStringLiteral("folder");
    if (entry.isSymlink)
        return QStringLiteral("link");
    return iconKindForName(entry.name);
}

void RemoteFileModel::fillDisplayCache(DisplayCache &cache, const SftpEntry &entry)
{
    if (cache.initialized)
        return;
    cache.iconKind = iconKindForEntry(entry);
    cache.sizeText = entry.sizeText();
    cache.modifiedText = entry.modified.isValid()
                             ? entry.modified.toString(QStringLiteral("MM-dd HH:mm"))
                             : QStringLiteral("—");
    const QString permission = entry.permissionText();
    cache.permissionText = permission.isEmpty() ? QStringLiteral("—") : permission;
    cache.initialized = true;
}

void RemoteFileModel::setEntries(QVector<SftpEntry> entries, bool alreadySorted)
{
    QSharedPointer<SftpEntryList> owned =
        QSharedPointer<SftpEntryList>::create(std::move(entries));
    setEntries(SftpEntryListPtr(owned), alreadySorted);
}

void RemoteFileModel::setEntries(SftpEntryListPtr entries, bool alreadySorted)
{
    m_entries = std::move(entries);
    m_entriesSorted = alreadySorted;
    m_displayCache.clear();
    m_iconCache.clear();
    rebuild();
}

int RemoteFileModel::entryCount() const
{
    return m_entries ? m_entries->size() : 0;
}

void RemoteFileModel::setShowHidden(bool show)
{
    if (m_showHidden == show)
        return;
    m_showHidden = show;
    rebuild();
}

SftpEntry RemoteFileModel::entryAt(int row) const
{
    if (!m_entries || row < 0 || row >= m_visibleRows.size())
        return {};
    return m_entries->at(m_visibleRows.at(row));
}

bool RemoteFileModel::containsName(const QString &name) const
{
    if (!m_entries)
        return false;
    return std::any_of(m_entries->cbegin(), m_entries->cend(),
                       [&name](const SftpEntry &entry) { return entry.name == name; });
}

int RemoteFileModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_visibleRows.size();
}

int RemoteFileModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant RemoteFileModel::data(const QModelIndex &index, int role) const
{
    if (!m_entries || !index.isValid() || index.row() < 0
        || index.row() >= m_visibleRows.size()) {
        return {};
    }
    const int sourceRow = m_visibleRows.at(index.row());
    const SftpEntry &entry = m_entries->at(sourceRow);
    DisplayCache &cache = m_displayCache[sourceRow];
    const Palette &palette = Theme::instance().palette();

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case NameColumn:
            return entry.name;
        case SizeColumn:
            fillDisplayCache(cache, entry);
            return cache.sizeText;
        case ModifiedColumn:
            fillDisplayCache(cache, entry);
            return cache.modifiedText;
        case PermissionColumn:
            fillDisplayCache(cache, entry);
            return cache.permissionText;
        default:
            return {};
        }
    case Qt::DecorationRole:
        if (index.column() == NameColumn) {
            fillDisplayCache(cache, entry);
            const QColor color = entry.isDirectory
                                     ? palette.accent
                                     : (entry.isSymlink ? palette.success : palette.textMuted);
            const QString key = cache.iconKind + QLatin1Char('|') + color.name(QColor::HexArgb);
            const auto existing = m_iconCache.constFind(key);
            if (existing != m_iconCache.cend())
                return existing.value();
            const QIcon icon = Icons::icon(cache.iconKind, color, 18);
            m_iconCache.insert(key, icon);
            return icon;
        }
        return {};
    case Qt::ForegroundRole:
        if (index.column() == NameColumn)
            return QColor(palette.text);
        return QColor(palette.textMuted);
    case Qt::TextAlignmentRole:
        if (index.column() == SizeColumn)
            return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
        return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
    case Qt::ToolTipRole:
        fillDisplayCache(cache, entry);
        return QStringLiteral("%1\n%2%3\n修改：%4")
            .arg(entry.path, cache.sizeText,
                 entry.isDirectory ? QStringLiteral(" · 文件夹") : QString(),
                 entry.modified.isValid()
                     ? entry.modified.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                     : QStringLiteral("未知"));
    default:
        return {};
    }
}

QVariant RemoteFileModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case NameColumn:
        return QStringLiteral("名称");
    case SizeColumn:
        return QStringLiteral("大小");
    case ModifiedColumn:
        return QStringLiteral("修改时间");
    case PermissionColumn:
        return QStringLiteral("权限");
    default:
        return {};
    }
}

void RemoteFileModel::sort(int column, Qt::SortOrder order)
{
    m_sortColumn = column;
    m_sortOrder = order;
    rebuild();
}

void RemoteFileModel::rebuild()
{
    beginResetModel();
    m_visibleRows.clear();
    if (!m_entries) {
        endResetModel();
        return;
    }
    m_visibleRows.reserve(m_entries->size());
    m_permissionKeys.resize(m_entries->size());
    m_nameKeys.clear();
    const bool unsortedDefaultNameOrder =
        !m_entriesSorted && m_sortColumn == NameColumn && m_sortOrder == Qt::AscendingOrder;
    if (m_sortColumn == PermissionColumn || unsortedDefaultNameOrder) {
        m_nameKeys.resize(m_entries->size());
        for (int index = 0; index < m_entries->size(); ++index)
            m_nameKeys[index] = m_entries->at(index).name.toCaseFolded();
    }
    for (int index = 0; index < m_entries->size(); ++index) {
        m_permissionKeys[index] = permissionSortKey(m_entries->at(index));
        const SftpEntry &entry = m_entries->at(index);
        if (!m_showHidden && entry.name.startsWith(QLatin1Char('.')))
            continue;
        m_visibleRows.append(index);
    }

    if (!m_entriesSorted || m_sortColumn != NameColumn || m_sortOrder != Qt::AscendingOrder) {
        std::sort(m_visibleRows.begin(), m_visibleRows.end(), [this](int left, int right) {
        const SftpEntry &a = m_entries->at(left);
        const SftpEntry &b = m_entries->at(right);
        if (a.isDirectory != b.isDirectory)
            return a.isDirectory;
        int comparison = 0;
        switch (m_sortColumn) {
        case SizeColumn:
            comparison = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
            break;
        case ModifiedColumn:
            comparison = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0);
            break;
        case PermissionColumn:
            comparison = m_permissionKeys.at(left) < m_permissionKeys.at(right)
                             ? -1
                             : (m_permissionKeys.at(left) > m_permissionKeys.at(right) ? 1 : 0);
            break;
        case NameColumn:
        default:
            comparison = QString::compare(a.name, b.name, Qt::CaseInsensitive);
            break;
        }
        if (comparison == 0) {
            if (m_sortColumn == PermissionColumn && m_nameKeys.size() == m_entries->size())
                comparison = QString::compare(m_nameKeys.at(left), m_nameKeys.at(right));
            else
                comparison = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        }
        return m_sortOrder == Qt::AscendingOrder ? comparison < 0 : comparison > 0;
        });
    }
    endResetModel();
}

} // namespace nyan::ui
