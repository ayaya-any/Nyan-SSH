#include "ui/Sidebar.h"

#include "ui/Icons.h"
#include "ui/MaterialWidgets.h"
#include "ui/Theme.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QFontMetrics>
#include <QHash>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <utility>

namespace nyan::ui {
namespace {

constexpr int kSessionRowHeight = 76;

bool profileNewer(const SessionProfile &a, const SessionProfile &b)
{
    const QDateTime at = a.lastUsedAt.isValid() ? a.lastUsedAt : a.createdAt;
    const QDateTime bt = b.lastUsedAt.isValid() ? b.lastUsedAt : b.createdAt;
    if (at != bt)
        return at > bt;
    const int byName = QString::compare(a.displayName(), b.displayName(), Qt::CaseInsensitive);
    if (byName != 0)
        return byName < 0;
    return QString::compare(a.id, b.id, Qt::CaseInsensitive) < 0;
}

quint64 profilesFingerprint(const QVector<SessionProfile> &profiles)
{
    quint64 hash = 1469598103934665603ull;
    const auto mixString = [&hash](const QString &value) {
        hash ^= qHash(value);
        hash *= 1099511628211ull;
    };
    for (const SessionProfile &profile : profiles) {
        mixString(profile.id);
        mixString(profile.name);
        mixString(profile.host);
        mixString(profile.username);
        mixString(profile.privateKeyPath);
        mixString(profile.color);
        hash ^= static_cast<quint64>(profile.port);
        hash *= 1099511628211ull;
        hash ^= static_cast<quint64>(profile.auth);
        hash *= 1099511628211ull;
        hash ^= profile.autoLogin ? 1ull : 0ull;
        hash *= 1099511628211ull;
        hash ^= profile.rememberPassword ? 1ull : 0ull;
        hash *= 1099511628211ull;
        hash ^= profile.hasPassword() ? 1ull : 0ull;
        hash *= 1099511628211ull;
        const QDateTime sortTime = profile.lastUsedAt.isValid() ? profile.lastUsedAt
                                                               : profile.createdAt;
        hash ^= sortTime.isValid()
                    ? static_cast<quint64>(sortTime.toMSecsSinceEpoch())
                    : 0ull;
        hash *= 1099511628211ull;
    }
    return hash;
}

bool profileDisplayEquals(const SessionProfile &a, const SessionProfile &b)
{
    return a.id == b.id
        && a.name == b.name
        && a.host == b.host
        && a.port == b.port
        && a.username == b.username
        && a.auth == b.auth
        && a.privateKeyPath == b.privateKeyPath
        && a.color == b.color
        && a.rememberPassword == b.rememberPassword
        && a.autoLogin == b.autoLogin
        && a.hasPassword() == b.hasPassword();
}

} // namespace

class SessionListModel final : public QAbstractListModel {
public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        NameRole,
        SubtitleRole,
        ColorRole,
        AuthRole,
        AutoLoginRole,
        UsableAutoLoginRole,
    };

    explicit SessionListModel(QObject *parent = nullptr)
        : QAbstractListModel(parent)
    {
    }

    void setProfiles(QVector<SessionProfile> profiles)
    {
        if (m_filter.isEmpty() && !m_profiles.isEmpty()
            && m_profiles.size() == profiles.size()) {
            QHash<QString, int> newRows;
            newRows.reserve(profiles.size());
            for (int index = 0; index < profiles.size(); ++index)
                newRows.insert(profiles.at(index).id, index);

            bool sameSet = true;
            for (const SessionProfile &profile : m_profiles) {
                if (!newRows.contains(profile.id)) {
                    sameSet = false;
                    break;
                }
            }

            if (sameSet) {
                bool sameOrder = true;
                for (int index = 0; index < profiles.size(); ++index) {
                    if (m_profiles.at(index).id != profiles.at(index).id) {
                        sameOrder = false;
                        break;
                    }
                }

                if (sameOrder) {
                    int firstChanged = -1;
                    int lastChanged = -1;
                    for (int index = 0; index < profiles.size(); ++index) {
                        if (profileDisplayEquals(m_profiles.at(index), profiles.at(index)))
                            continue;
                        if (firstChanged < 0)
                            firstChanged = index;
                        lastChanged = index;
                    }
                    m_profiles = std::move(profiles);
                    m_filterKeys.clear();
                    m_filterKeysValid = false;
                    if (firstChanged >= 0)
                        emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
                    return;
                }

                QModelIndexList oldIndexes = persistentIndexList();
                QModelIndexList newIndexes;
                newIndexes.reserve(oldIndexes.size());
                bool mappedAll = true;
                for (const QModelIndex &oldIndex : oldIndexes) {
                    if (!oldIndex.isValid() || oldIndex.row() < 0
                        || oldIndex.row() >= m_profiles.size()) {
                        mappedAll = false;
                        break;
                    }
                    const int newRow = newRows.value(m_profiles.at(oldIndex.row()).id, -1);
                    if (newRow < 0) {
                        mappedAll = false;
                        break;
                    }
                    newIndexes.append(oldIndex.sibling(newRow, oldIndex.column()));
                }

                if (mappedAll) {
                    emit layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
                    m_profiles = std::move(profiles);
                    m_filterKeys.clear();
                    m_filterKeysValid = false;
                    changePersistentIndexList(oldIndexes, newIndexes);
                    emit layoutChanged({}, QAbstractItemModel::VerticalSortHint);
                    return;
                }
            }
        }

        beginResetModel();
        m_profiles = std::move(profiles);
        m_filterKeys.clear();
        m_filterKeysValid = false;
        if (!m_filter.isEmpty())
            rebuildFilterKeys();
        rebuildVisibleRows();
        endResetModel();
    }

    void setFilter(const QString &text)
    {
        const QString normalized = text.trimmed().toCaseFolded();
        if (normalized == m_filter)
            return;

        beginResetModel();
        m_filter = normalized;
        if (!m_filter.isEmpty() && !m_filterKeysValid)
            rebuildFilterKeys();
        rebuildVisibleRows();
        endResetModel();
    }

    int totalCount() const { return m_profiles.size(); }

    QString idAt(int row) const
    {
        const int profileIndex = indexForRow(row);
        return profileIndex >= 0 ? m_profiles.at(profileIndex).id : QString();
    }

    const SessionProfile *profileAt(int row) const
    {
        const int profileIndex = indexForRow(row);
        return profileIndex >= 0 ? &m_profiles.at(profileIndex) : nullptr;
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        if (parent.isValid())
            return 0;
        return m_filter.isEmpty() ? m_profiles.size() : m_visibleRows.size();
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        const SessionProfile *profile = profileAt(index.row());
        if (!profile || index.column() != 0)
            return {};

        switch (role) {
        case Qt::DisplayRole:
        case NameRole:
        case Qt::AccessibleTextRole:
            return profile->displayName();
        case Qt::ToolTipRole:
            return QStringLiteral("%1\n%2").arg(profile->displayName(), profile->subtitle());
        case Qt::AccessibleDescriptionRole:
        case SubtitleRole:
            return profile->subtitle();
        case Qt::UserRole:
        case IdRole:
            return profile->id;
        case ColorRole:
            return QColor(profile->color.isEmpty() ? SessionProfile::defaultColorFor(profile->id)
                                                   : profile->color);
        case AuthRole:
            return static_cast<int>(profile->auth);
        case AutoLoginRole:
            return profile->autoLogin;
        case UsableAutoLoginRole:
            return profile->isUsableForAutoLogin();
        default:
            return {};
        }
    }

private:
    int indexForRow(int row) const
    {
        if (row < 0 || row >= rowCount())
            return -1;
        if (m_filter.isEmpty())
            return row;
        return m_visibleRows.at(row);
    }

    void rebuildFilterKeys()
    {
        m_filterKeys.clear();
        m_filterKeys.reserve(m_profiles.size());
        for (const SessionProfile &profile : m_profiles) {
            QString key = profile.displayName();
            key += QChar(u'\n');
            key += profile.subtitle();
            key += QChar(u'\n');
            key += profile.username;
            m_filterKeys.append(key.toCaseFolded());
        }
        m_filterKeysValid = true;
    }

    void rebuildVisibleRows()
    {
        m_visibleRows.clear();
        if (m_filter.isEmpty())
            return;

        m_visibleRows.reserve(m_filterKeys.size());
        for (int index = 0; index < m_filterKeys.size(); ++index) {
            if (m_filterKeys.at(index).contains(m_filter, Qt::CaseSensitive))
                m_visibleRows.append(index);
        }
    }

    QVector<SessionProfile> m_profiles;
    QStringList m_filterKeys;
    QVector<int> m_visibleRows;
    QString m_filter;
    bool m_filterKeysValid = false;
};

namespace {

struct TagSpec {
    QString text;
    QColor color;
};

void drawTag(QPainter *painter, qreal &x, qreal top, qreal right, const TagSpec &tag)
{
    const QFont font = Theme::instance().uiFont(8, QFont::Medium);
    const QFontMetricsF metrics(font);
    const qreal width = metrics.horizontalAdvance(tag.text) + 12.0;
    const qreal height = 18.0;
    if (x + width > right)
        return;

    const QRectF bounds(x, top, width, height);
    QColor background = tag.color;
    background.setAlpha(32);
    QColor border = tag.color;
    border.setAlpha(90);

    painter->setFont(font);
    painter->setPen(QPen(border, 1.0));
    painter->setBrush(background);
    painter->drawRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), 5.0, 5.0);
    painter->setPen(tag.color.lighter(120));
    painter->drawText(bounds, Qt::AlignCenter, tag.text);
    x += width + 5.0;
}

class SessionListDelegate final : public QStyledItemDelegate {
public:
    explicit SessionListDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return QSize(qMax(1, option.rect.width()), kSessionRowHeight);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const Palette &palette = Theme::instance().palette();
        const QRectF itemRect(option.rect);
        const QRectF card = itemRect.adjusted(1.0, 3.0, -1.0, -3.0);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        const bool selected = option.state.testFlag(QStyle::State_Selected);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setRenderHint(QPainter::TextAntialiasing, true);
        painter->setClipRect(itemRect);

        const QColor surface = hovered || selected ? palette.surfaceHover : palette.surface;
        const QColor border = hovered || selected ? palette.alpha(palette.accent, 145)
                                                  : palette.border;
        painter->setPen(QPen(border, 1.0));
        painter->setBrush(surface);
        painter->drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 11.0, 11.0);

        const QColor color = index.data(SessionListModel::ColorRole).value<QColor>();
        const QRectF avatar(card.left() + 11.0, card.center().y() - 19.0, 38.0, 38.0);
        QColor avatarBackground = color;
        avatarBackground.setAlpha(36);
        QColor avatarBorder = color;
        avatarBorder.setAlpha(85);
        painter->setPen(QPen(avatarBorder, 1.0));
        painter->setBrush(avatarBackground);
        painter->drawRoundedRect(avatar.adjusted(0.5, 0.5, -0.5, -0.5), 11.0, 11.0);

        const qreal dpr = option.widget ? option.widget->devicePixelRatioF() : 1.0;
        const QPixmap avatarIcon = Icons::pixmap(QStringLiteral("server"), color, 20, dpr);
        if (!avatarIcon.isNull()) {
            painter->drawPixmap(QRectF(avatar.left() + 9.0, avatar.top() + 9.0, 20.0, 20.0),
                                avatarIcon, QRectF(avatarIcon.rect()));
        }

        const QPixmap chevron = Icons::pixmap(QStringLiteral("chevron-right"),
                                               palette.textFaint, 16, dpr);
        const qreal chevronRight = card.right() - 10.0;
        if (!chevron.isNull()) {
            painter->drawPixmap(QRectF(chevronRight - 16.0, card.center().y() - 8.0, 16.0, 16.0),
                                chevron, QRectF(chevron.rect()));
        }

        const qreal textLeft = avatar.right() + 11.0;
        const qreal textRight = chevronRight - 24.0;
        const qreal textWidth = qMax(0.0, textRight - textLeft);

        const QFont nameFont = Theme::instance().uiFont(9, QFont::DemiBold);
        const QFontMetrics nameMetrics(nameFont);
        const QString name = nameMetrics.elidedText(index.data(Qt::DisplayRole).toString(),
                                                     Qt::ElideRight, qRound(textWidth));
        painter->setFont(nameFont);
        painter->setPen(palette.text);
        painter->drawText(QRectF(textLeft, card.top() + 5.0, textWidth, 18.0),
                          Qt::AlignLeft | Qt::AlignVCenter, name);

        const QFont subtitleFont = Theme::instance().uiFont(8);
        const QFontMetrics subtitleMetrics(subtitleFont);
        const QString subtitle = subtitleMetrics.elidedText(
            index.data(SessionListModel::SubtitleRole).toString(), Qt::ElideRight,
            qRound(textWidth));
        painter->setFont(subtitleFont);
        painter->setPen(palette.textMuted);
        painter->drawText(QRectF(textLeft, card.top() + 23.0, textWidth, 15.0),
                          Qt::AlignLeft | Qt::AlignVCenter, subtitle);

        std::array<TagSpec, 4> tags;
        int tagCount = 0;
        const bool autoLogin = index.data(SessionListModel::AutoLoginRole).toBool();
        const bool usableAutoLogin = index.data(SessionListModel::UsableAutoLoginRole).toBool();
        const auto auth = static_cast<AuthType>(index.data(SessionListModel::AuthRole).toInt());
        const bool autoTag = autoLogin && usableAutoLogin;
        if (autoTag)
            tags[tagCount++] = {QStringLiteral("自动登录"), palette.success};
        if (auth == AuthType::PublicKey)
            tags[tagCount++] = {QStringLiteral("密钥"), palette.warning};
        else if (!autoTag)
            tags[tagCount++] = {QStringLiteral("密码"), color};
        if (autoLogin && !usableAutoLogin)
            tags[tagCount++] = {QStringLiteral("待补全"), palette.textMuted};

        qreal tagX = textLeft;
        const qreal tagTop = card.top() + 43.0;
        for (int tagIndex = 0; tagIndex < tagCount; ++tagIndex)
            drawTag(painter, tagX, tagTop, textRight, tags.at(tagIndex));

        painter->restore();
    }
};

} // namespace

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("sidebar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(300);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    m_expanded = new QWidget(this);
    outer->addWidget(m_expanded);

    auto *root = new QVBoxLayout(m_expanded);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);
    auto *newButton = new MButton(QStringLiteral("新建连接"), MButton::Variant::Filled);
    newButton->setIconName(QStringLiteral("plus"));
    connect(newButton, &QAbstractButton::clicked, this, &Sidebar::newConnectionRequested);
    topRow->addWidget(newButton, 1);
    auto *collapseButton = new MIconButton(QStringLiteral("chevron-left"),
                                           QStringLiteral("收起侧边栏 (Ctrl+B)"), m_expanded);
    collapseButton->setButtonSize(34);
    connect(collapseButton, &QAbstractButton::clicked, this, [this] {
        setCollapsed(true);
        emit collapsedChanged(true);
    });
    topRow->addWidget(collapseButton, 0, Qt::AlignVCenter);
    root->addLayout(topRow);

    m_search = new MTextField(QStringLiteral("搜索会话"), QStringLiteral("search"));
    m_search->setPlaceholder(QStringLiteral("名称、主机或用户名"));
    connect(m_search, &MTextField::textChanged, this, [this](const QString &) { applyFilter(); });
    root->addWidget(m_search);

    auto *sectionRow = new QHBoxLayout;
    sectionRow->setContentsMargins(2, 4, 2, 0);
    auto *section = new QLabel(QStringLiteral("会话"));
    section->setProperty("role", QStringLiteral("muted"));
    section->setFont(Theme::instance().uiFont(9, QFont::DemiBold));
    sectionRow->addWidget(section);
    sectionRow->addStretch();
    m_countLabel = new QLabel;
    m_countLabel->setProperty("role", QStringLiteral("faint"));
    m_countLabel->setFont(Theme::instance().uiFont(8));
    sectionRow->addWidget(m_countLabel);
    root->addLayout(sectionRow);

    m_listModel = new SessionListModel(this);
    m_listModel->setObjectName(QStringLiteral("sessionListModel"));

    m_listStack = new QStackedWidget;
    m_listStack->setObjectName(QStringLiteral("sessionListStack"));
    m_listStack->setFrameShape(QFrame::NoFrame);
    m_listStack->setStyleSheet(
        QStringLiteral("QStackedWidget, QWidget#sessionEmptyPage { background: transparent; "
                       "border: none; }"));

    m_listView = new QListView(m_listStack);
    m_listView->setObjectName(QStringLiteral("sessionListView"));
    m_listView->setModel(m_listModel);
    m_listView->setItemDelegate(new SessionListDelegate(m_listView));
    m_listView->setFrameShape(QFrame::NoFrame);
    m_listView->setUniformItemSizes(true);
    m_listView->setBatchSize(64);
    m_listView->setLayoutMode(QListView::Batched);
    m_listView->setResizeMode(QListView::Adjust);
    m_listView->setMovement(QListView::Static);
    m_listView->setFlow(QListView::TopToBottom);
    m_listView->setWrapping(false);
    m_listView->setWordWrap(false);
    m_listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_listView->setSelectionMode(QAbstractItemView::NoSelection);
    m_listView->setAlternatingRowColors(false);
    m_listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_listView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_listView->setMouseTracking(true);
    m_listView->viewport()->setMouseTracking(true);
    m_listView->viewport()->setAttribute(Qt::WA_Hover, true);
    m_listView->setStyleSheet(
        QStringLiteral("QListView { background: transparent; border: none; outline: 0; }"));
    m_listStack->addWidget(m_listView);

    m_emptyPage = new QWidget(m_listStack);
    m_emptyPage->setObjectName(QStringLiteral("sessionEmptyPage"));
    auto *emptyLayout = new QVBoxLayout(m_emptyPage);
    emptyLayout->setContentsMargins(12, 12, 12, 12);
    emptyLayout->addStretch();
    m_emptyLabel = new QLabel(QStringLiteral("还没有保存的会话\n点击上方按钮创建第一个连接"));
    m_emptyLabel->setObjectName(QStringLiteral("sessionEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setProperty("role", QStringLiteral("faint"));
    m_emptyLabel->setFont(Theme::instance().uiFont(9));
    emptyLayout->addWidget(m_emptyLabel);
    emptyLayout->addStretch();
    m_listStack->addWidget(m_emptyPage);
    root->addWidget(m_listStack, 1);

    connect(m_listView, &QListView::clicked, this, [this](const QModelIndex &index) {
        const QString id = m_listModel->idAt(index.row());
        if (!id.isEmpty())
            emit connectRequested(id);
    });
    connect(m_listView, &QWidget::customContextMenuRequested, this, &Sidebar::showContextMenu);

    auto *footerCard = new MCard;
    footerCard->setFixedHeight(54);
    auto *footerLayout = new QHBoxLayout(footerCard);
    footerLayout->setContentsMargins(12, 8, 8, 8);
    footerLayout->setSpacing(8);
    m_footerDot = new QLabel;
    m_footerDot->setFixedSize(8, 8);
    m_footerDot->setStyleSheet(QStringLiteral("background:%1;border-radius:4px;")
                                   .arg(Theme::instance().palette().textFaint.name()));
    footerLayout->addWidget(m_footerDot);
    m_footerLabel = new QLabel(QStringLiteral("暂无活动会话"));
    m_footerLabel->setProperty("role", QStringLiteral("muted"));
    m_footerLabel->setFont(Theme::instance().uiFont(8));
    footerLayout->addWidget(m_footerLabel, 1);
    auto *settings = new MIconButton(QStringLiteral("settings"), QStringLiteral("设置"), footerCard);
    settings->setButtonSize(30);
    connect(settings, &QAbstractButton::clicked, this, &Sidebar::settingsRequested);
    footerLayout->addWidget(settings);
    root->addWidget(footerCard);

    m_rail = new QWidget(this);
    m_rail->setFixedWidth(46);
    auto *railLayout = new QVBoxLayout(m_rail);
    railLayout->setContentsMargins(7, 10, 7, 10);
    railLayout->setSpacing(8);
    auto *expandButton = new MIconButton(QStringLiteral("chevron-right"),
                                         QStringLiteral("展开侧边栏 (Ctrl+B)"), m_rail);
    expandButton->setButtonSize(32);
    connect(expandButton, &QAbstractButton::clicked, this, [this] {
        setCollapsed(false);
        emit collapsedChanged(false);
    });
    railLayout->addWidget(expandButton, 0, Qt::AlignHCenter);
    auto *railNewButton = new MIconButton(QStringLiteral("plus"), QStringLiteral("新建连接"), m_rail);
    railNewButton->setButtonSize(32);
    connect(railNewButton, &QAbstractButton::clicked, this, &Sidebar::newConnectionRequested);
    railLayout->addWidget(railNewButton, 0, Qt::AlignHCenter);
    railLayout->addStretch();
    auto *railSettings = new MIconButton(QStringLiteral("settings"), QStringLiteral("设置"), m_rail);
    railSettings->setButtonSize(32);
    connect(railSettings, &QAbstractButton::clicked, this, &Sidebar::settingsRequested);
    railLayout->addWidget(railSettings, 0, Qt::AlignHCenter);
    outer->addWidget(m_rail);

    setCollapsed(false);
    updateListState();

    connect(&Theme::instance(), &Theme::changed, this, [this] {
        update();
        if (m_listView)
            m_listView->viewport()->update();
        if (m_emptyLabel)
            m_emptyLabel->setFont(Theme::instance().uiFont(9));
        if (m_footerLabel)
            m_footerLabel->setFont(Theme::instance().uiFont(8));
        setActiveSessionCount(m_activeCount);
    });
}

void Sidebar::setCollapsed(bool collapsed)
{
    m_collapsed = collapsed;
    if (m_expanded)
        m_expanded->setVisible(!collapsed);
    if (m_rail)
        m_rail->setVisible(collapsed);
    setFixedWidth(collapsed ? 46 : 300);
    updateGeometry();
}

void Sidebar::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    QColor background = palette.sidebar;
    if (m_backdropActive)
        background.setAlpha(218);
    QPainter painter(this);
    painter.fillRect(rect(), background);
    painter.setPen(QPen(palette.border, 1));
    painter.drawLine(width() - 1, 0, width() - 1, height());
}

void Sidebar::setBackdropActive(bool active)
{
    if (m_backdropActive == active)
        return;
    m_backdropActive = active;
    update();
}

void Sidebar::setProfiles(const QVector<SessionProfile> &profiles)
{
    setProfiles(profiles, 0);
}

void Sidebar::setProfiles(const QVector<SessionProfile> &profiles, quint64 revision)
{
    if (revision != 0 && m_profilesRevision != 0 && revision == m_profilesRevision)
        return;

    quint64 fingerprint = 0;
    if (revision == 0) {
        fingerprint = profilesFingerprint(profiles);
        if (m_profilesFingerprintValid && fingerprint == m_profilesFingerprint)
            return;
    }

    QVector<SessionProfile> sorted = profiles;
    std::sort(sorted.begin(), sorted.end(), profileNewer);

    m_profilesRevision = revision;
    m_profilesFingerprint = revision == 0 ? fingerprint : 0;
    m_profilesFingerprintValid = revision == 0;
    if (m_listModel)
        m_listModel->setProfiles(std::move(sorted));
    updateListState();
}

void Sidebar::applyFilter()
{
    if (!m_listModel)
        return;
    m_listModel->setFilter(m_search ? m_search->text() : QString());
    updateListState();
}

void Sidebar::updateListState()
{
    const int total = m_listModel ? m_listModel->totalCount() : 0;
    const int visible = m_listModel ? m_listModel->rowCount() : 0;
    const bool filtering = m_search && !m_search->text().trimmed().isEmpty();

    if (m_countLabel) {
        if (filtering)
            m_countLabel->setText(QStringLiteral("%1 / %2 个").arg(visible).arg(total));
        else
            m_countLabel->setText(QStringLiteral("%1 个").arg(total));
    }

    if (m_emptyLabel) {
        if (total == 0) {
            m_emptyLabel->setText(
                QStringLiteral("还没有保存的会话\n点击上方按钮创建第一个连接"));
        } else if (visible == 0) {
            m_emptyLabel->setText(QStringLiteral("没有匹配的会话"));
        }
    }

    if (m_listStack)
        m_listStack->setCurrentWidget(visible > 0 ? m_listView : m_emptyPage);
}

void Sidebar::showContextMenu(const QPoint &position)
{
    if (!m_listModel || !m_listView)
        return;
    const QModelIndex index = m_listView->indexAt(position);
    if (!index.isValid())
        return;
    const QString id = m_listModel->idAt(index.row());
    if (id.isEmpty())
        return;

    QMenu menu(m_listView);
    QAction *connectAction = menu.addAction(QStringLiteral("连接"));
    QAction *editAction = menu.addAction(QStringLiteral("编辑"));
    QAction *duplicateAction = menu.addAction(QStringLiteral("复制会话"));
    menu.addSeparator();
    QAction *deleteAction = menu.addAction(QStringLiteral("删除"));
    QAction *chosen = menu.exec(m_listView->viewport()->mapToGlobal(position));
    if (!chosen)
        return;
    if (chosen == connectAction)
        emit connectRequested(id);
    else if (chosen == editAction)
        emit editRequested(id);
    else if (chosen == duplicateAction)
        emit duplicateRequested(id);
    else if (chosen == deleteAction)
        emit deleteRequested(id);
}

void Sidebar::setActiveSessionCount(int count)
{
    m_activeCount = count;
    setFooterText(count > 0 ? QStringLiteral("%1 个活动会话").arg(count)
                           : QStringLiteral("暂无活动会话"));
    if (m_footerDot) {
        const QColor color = count > 0 ? Theme::instance().palette().success
                                       : Theme::instance().palette().textFaint;
        m_footerDot->setStyleSheet(
            QStringLiteral("background:%1;border-radius:4px;").arg(color.name()));
    }
}

void Sidebar::setFooterText(const QString &text)
{
    if (m_footerLabel)
        m_footerLabel->setText(text);
}

} // namespace nyan::ui
