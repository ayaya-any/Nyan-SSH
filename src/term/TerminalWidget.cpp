#include "term/TerminalWidget.h"

#include "ui/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace nyan::term {


namespace {

constexpr int kBlinkIntervalMs = 530;
constexpr int kCompletionCommandRole = Qt::UserRole;
constexpr int kCompletionKindRole = Qt::UserRole + 1;

const QStringList &defaultCompletionCommands()
{
    static const QStringList commands = {
        QStringLiteral("alias"),       QStringLiteral("ansible"),    QStringLiteral("apachectl"),
        QStringLiteral("apt"),         QStringLiteral("apt-get"),    QStringLiteral("awk"),
        QStringLiteral("base64"),      QStringLiteral("bash"),       QStringLiteral("brew"),
        QStringLiteral("cal"),         QStringLiteral("cargo"),      QStringLiteral("cat"),
        QStringLiteral("cd"),          QStringLiteral("chmod"),      QStringLiteral("chown"),
        QStringLiteral("clear"),       QStringLiteral("cmake"),      QStringLiteral("cp"),
        QStringLiteral("crontab"),     QStringLiteral("curl"),       QStringLiteral("date"),
        QStringLiteral("df"),          QStringLiteral("dmesg"),      QStringLiteral("dnf"),
        QStringLiteral("docker"),      QStringLiteral("du"),         QStringLiteral("echo"),
        QStringLiteral("env"),         QStringLiteral("export"),     QStringLiteral("find"),
        QStringLiteral("firewall-cmd"), QStringLiteral("free"),       QStringLiteral("git"),
        QStringLiteral("go"),          QStringLiteral("grep"),       QStringLiteral("gzip"),
        QStringLiteral("head"),        QStringLiteral("helm"),       QStringLiteral("history"),
        QStringLiteral("htop"),        QStringLiteral("ifconfig"),   QStringLiteral("ip"),
        QStringLiteral("iptables"),    QStringLiteral("java"),       QStringLiteral("journalctl"),
        QStringLiteral("kubectl"),     QStringLiteral("less"),       QStringLiteral("ln"),
        QStringLiteral("ls"),          QStringLiteral("lsof"),       QStringLiteral("make"),
        QStringLiteral("md5sum"),      QStringLiteral("mkdir"),      QStringLiteral("mongosh"),
        QStringLiteral("more"),        QStringLiteral("mount"),      QStringLiteral("mv"),
        QStringLiteral("mysql"),       QStringLiteral("nano"),       QStringLiteral("netstat"),
        QStringLiteral("nginx"),       QStringLiteral("nmap"),       QStringLiteral("node"),
        QStringLiteral("npm"),         QStringLiteral("openssl"),    QStringLiteral("pacman"),
        QStringLiteral("passwd"),      QStringLiteral("ping"),       QStringLiteral("pip3"),
        QStringLiteral("pkill"),       QStringLiteral("podman"),     QStringLiteral("poweroff"),
        QStringLiteral("ps"),          QStringLiteral("psql"),       QStringLiteral("python3"),
        QStringLiteral("pwd"),         QStringLiteral("reboot"),     QStringLiteral("redis-cli"),
        QStringLiteral("rm"),          QStringLiteral("rmdir"),      QStringLiteral("rsync"),
        QStringLiteral("scp"),         QStringLiteral("screen"),     QStringLiteral("sed"),
        QStringLiteral("service"),     QStringLiteral("sha256sum"),  QStringLiteral("shutdown"),
        QStringLiteral("sort"),        QStringLiteral("source"),     QStringLiteral("ss"),
        QStringLiteral("ssh"),         QStringLiteral("ssh-add"),    QStringLiteral("ssh-keygen"),
        QStringLiteral("strace"),      QStringLiteral("su"),         QStringLiteral("sudo"),
        QStringLiteral("systemctl"),   QStringLiteral("tail"),       QStringLiteral("tar"),
        QStringLiteral("tee"),         QStringLiteral("terraform"),  QStringLiteral("tmux"),
        QStringLiteral("top"),         QStringLiteral("touch"),      QStringLiteral("ufw"),
        QStringLiteral("umount"),      QStringLiteral("uname"),      QStringLiteral("uniq"),
        QStringLiteral("unzip"),       QStringLiteral("useradd"),    QStringLiteral("usermod"),
        QStringLiteral("vim"),         QStringLiteral("watch"),      QStringLiteral("wc"),
        QStringLiteral("wget"),        QStringLiteral("whoami"),     QStringLiteral("xargs"),
        QStringLiteral("yum"),         QStringLiteral("zip"),
    };
    return commands;
}

class CompletionItemDelegate : public QStyledItemDelegate {
public:
    explicit CompletionItemDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const ui::Palette &palette = ui::Theme::instance().palette();
        const bool selected = option.state & QStyle::State_Selected;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        if (selected) {
            QColor fill = palette.accent;
            fill.setAlpha(52);
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            painter->drawRoundedRect(QRectF(option.rect).adjusted(3, 2, -3, -2), 5, 5);
        }

        const QString command = index.data(kCompletionCommandRole).toString();
        const QString kind = index.data(kCompletionKindRole).toString();
        const QFont commandFont = ui::Theme::instance().monoFont(9.5);
        const QFont kindFont = ui::Theme::instance().uiFont(8);

        painter->setFont(commandFont);
        painter->setPen(palette.text);
        const int kindWidth = QFontMetrics(kindFont).horizontalAdvance(kind) + 20;
        const QRect commandRect = option.rect.adjusted(12, 0, -kindWidth, 0);
        painter->drawText(commandRect, Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(commandFont).elidedText(command, Qt::ElideRight,
                                                               commandRect.width()));

        painter->setFont(kindFont);
        painter->setPen(palette.textMuted);
        painter->drawText(option.rect.adjusted(0, 0, -12, 0), Qt::AlignVCenter | Qt::AlignRight,
                          kind);
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        const QFontMetrics metrics(ui::Theme::instance().monoFont(9.5));
        return QSize(240, qMax(28, metrics.height() + 10));
    }
};

int promptCommandStart(const QString &line, bool *detected)
{
    static const QStringList markers = {
        QStringLiteral("$ "), QStringLiteral("# "), QStringLiteral("% "),
        QStringLiteral("❯ "), QStringLiteral("λ "), QStringLiteral("> "),
    };
    int start = 0;
    int markerPosition = -1;
    int markerLength = 0;
    for (const QString &marker : markers) {
        const int position = line.indexOf(marker);
        if (position < 0)
            continue;
        if (markerPosition < 0 || position < markerPosition
            || (position == markerPosition && marker.size() > markerLength)) {
            markerPosition = position;
            markerLength = marker.size();
        }
    }
    if (detected)
        *detected = markerPosition >= 0;
    if (markerPosition >= 0)
        start = markerPosition + markerLength;
    while (start < line.size() && line.at(start).isSpace())
        ++start;
    return start;
}

QByteArray keySequence(int key, bool applicationCursor)
{
    switch (key) {
    case Qt::Key_Up:
        return applicationCursor ? QByteArrayLiteral("\x1bOA") : QByteArrayLiteral("\x1b[A");
    case Qt::Key_Down:
        return applicationCursor ? QByteArrayLiteral("\x1bOB") : QByteArrayLiteral("\x1b[B");
    case Qt::Key_Right:
        return applicationCursor ? QByteArrayLiteral("\x1bOC") : QByteArrayLiteral("\x1b[C");
    case Qt::Key_Left:
        return applicationCursor ? QByteArrayLiteral("\x1bOD") : QByteArrayLiteral("\x1b[D");
    case Qt::Key_Home:
        return applicationCursor ? QByteArrayLiteral("\x1bOH") : QByteArrayLiteral("\x1b[H");
    case Qt::Key_End:
        return applicationCursor ? QByteArrayLiteral("\x1bOF") : QByteArrayLiteral("\x1b[F");
    case Qt::Key_Insert:
        return QByteArrayLiteral("\x1b[2~");
    case Qt::Key_Delete:
        return QByteArrayLiteral("\x1b[3~");
    case Qt::Key_PageUp:
        return QByteArrayLiteral("\x1b[5~");
    case Qt::Key_PageDown:
        return QByteArrayLiteral("\x1b[6~");
    case Qt::Key_Backtab:
        return QByteArrayLiteral("\x1b[Z");
    case Qt::Key_F1:
        return QByteArrayLiteral("\x1bOP");
    case Qt::Key_F2:
        return QByteArrayLiteral("\x1bOQ");
    case Qt::Key_F3:
        return QByteArrayLiteral("\x1bOR");
    case Qt::Key_F4:
        return QByteArrayLiteral("\x1bOS");
    case Qt::Key_F5:
        return QByteArrayLiteral("\x1b[15~");
    case Qt::Key_F6:
        return QByteArrayLiteral("\x1b[17~");
    case Qt::Key_F7:
        return QByteArrayLiteral("\x1b[18~");
    case Qt::Key_F8:
        return QByteArrayLiteral("\x1b[19~");
    case Qt::Key_F9:
        return QByteArrayLiteral("\x1b[20~");
    case Qt::Key_F10:
        return QByteArrayLiteral("\x1b[21~");
    case Qt::Key_F11:
        return QByteArrayLiteral("\x1b[23~");
    case Qt::Key_F12:
        return QByteArrayLiteral("\x1b[24~");
    default:
        return {};
    }
}

} // namespace

TerminalWidget::TerminalWidget(QWidget *parent)
    : QWidget(parent)
    , m_screen(100, 30)
{
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled, true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setCursor(Qt::IBeamCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    m_screen.setMaxScrollback(5000);
    updateMetrics();

    m_blinkTimer = new QTimer(this);
    m_blinkTimer->setInterval(kBlinkIntervalMs);
    connect(m_blinkTimer, &QTimer::timeout, this, [this] {
        m_cursorOn = !m_cursorOn;
        const QRect rect = cursorRect();
        if (rect.isEmpty())
            update();
        else
            update(rect);
    });

    m_searchRefreshTimer = new QTimer(this);
    m_searchRefreshTimer->setSingleShot(true);
    m_searchRefreshTimer->setInterval(120);
    connect(m_searchRefreshTimer, &QTimer::timeout, this, &TerminalWidget::rebuildSearchMatches);

    m_renderTimer = new QTimer(this);
    m_renderTimer->setSingleShot(true);
    m_renderTimer->setInterval(16);
    connect(m_renderTimer, &QTimer::timeout, this, [this] {
        const bool full = m_pendingRenderFull;
        const QRegion region = m_pendingRenderRegion;
        m_pendingRenderFull = false;
        m_pendingRenderRegion = QRegion();
        if (full || region.isEmpty())
            update();
        else
            update(region);
    });

    m_completionModel.setBuiltInCommands(defaultCompletionCommands());
    m_completionPopup = new QListWidget(this);
    m_completionPopup->setObjectName(QStringLiteral("commandCompletionPopup"));
    m_completionPopup->setFocusPolicy(Qt::NoFocus);
    m_completionPopup->setSelectionMode(QAbstractItemView::SingleSelection);
    m_completionPopup->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_completionPopup->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_completionPopup->setUniformItemSizes(true);
    m_completionPopup->setFrameShape(QFrame::NoFrame);
    m_completionPopup->setMouseTracking(true);
    m_completionPopup->setItemDelegate(new CompletionItemDelegate(m_completionPopup));
    m_completionPopup->hide();
    connect(m_completionPopup, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item)
            acceptCompletion(m_completionPopup->row(item));
    });

    m_completionRefreshTimer = new QTimer(this);
    m_completionRefreshTimer->setSingleShot(true);
    m_completionRefreshTimer->setInterval(30);
    connect(m_completionRefreshTimer, &QTimer::timeout, this,
            [this] { refreshCompletionPopup(false); });
    updateCompletionPopupStyle();

    connect(&ui::Theme::instance(), &ui::Theme::changed, this, [this] {
        m_ansiColorCacheValid = false;
        updateMetrics();
        updateCompletionPopupStyle();
        update();
    });
}

void TerminalWidget::updateMetrics()
{
    m_baseFont = ui::Theme::instance().monoFont(m_fontSize, m_fontFamily);
    m_boldFont = m_baseFont;
    m_boldFont.setBold(true);
    m_italicFont = m_baseFont;
    m_italicFont.setItalic(true);
    m_boldItalicFont = m_boldFont;
    m_boldItalicFont.setItalic(true);

    const QFontMetricsF metrics(m_baseFont);
    m_cellWidth = qMax(4, qCeil(metrics.horizontalAdvance(QStringLiteral("M"))));
    m_cellHeight = qMax(10, qCeil(metrics.height()));
    m_ascent = qCeil(metrics.ascent());
    setFont(m_baseFont);
}

void TerminalWidget::recomputeGrid()
{
    const int availableWidth = width() - m_paddingLeft - m_paddingRight;
    const int availableHeight = height() - m_paddingTop - m_paddingBottom;
    if (availableWidth < 20 || availableHeight < 20)
        return;

    const int columns = qBound(2, availableWidth / qMax(1, m_cellWidth), 1000);
    const int rows = qBound(2, availableHeight / qMax(1, m_cellHeight), 400);
    if (columns == m_screen.columns() && rows == m_screen.rows())
        return;

    m_screen.resize(columns, rows);
    const TerminalScreen::RowChanges changes = m_screen.takeRowChanges();
    if (!m_searchQuery.isEmpty()) {
        updateSearchCache(changes);
    } else {
        m_searchCacheDirty = true;
        m_searchLineCache.clear();
        m_searchColumnCache.clear();
    }
    m_scrollOffset = qBound(0, m_scrollOffset, m_screen.scrollbackLines());
    emit sizeChanged(columns, rows);
    update();
}

void TerminalWidget::feed(const QByteArray &data)
{
    if (data.isEmpty())
        return;

    const int previousTotal = m_screen.totalLines();
    const int previousCursorRow = m_screen.absoluteRow(m_screen.cursorRow());
    m_screen.feed(data);
    const TerminalScreen::RowChanges changes = m_screen.takeRowChanges();
    if (!m_searchQuery.isEmpty())
        updateSearchCache(changes);
    else
        m_searchCacheDirty = true;

    QString title;
    if (m_screen.takeTitleChanged(&title)) {
        m_lastTitle = title;
        emit titleChanged(title);
    }
    if (m_screen.takeBell())
        emit bell();
    const QByteArray response = m_screen.takeResponse();
    if (!response.isEmpty())
        emit responseData(response);

    if (m_screen.isAltScreen()) {
        m_scrollOffset = 0;
    } else if (m_scrollOffset > 0) {
        const int delta = m_screen.totalLines() - previousTotal;
        m_scrollOffset = qBound(0, m_scrollOffset + qMax(0, delta), m_screen.scrollbackLines());
    }
    if (!m_searchQuery.isEmpty())
        scheduleSearchRefresh();
    scheduleCompletionRefresh();

    if (changes.all || m_scrollOffset > 0 || m_screen.isAltScreen()
        || !m_searchQuery.isEmpty()) {
        scheduleRender();
        return;
    }

    const int top = m_screen.screenTop() - m_scrollOffset;
    const int rows = m_screen.rows();
    QRegion region;
    const auto addRow = [&](int absoluteRow) {
        if (absoluteRow < top || absoluteRow >= top + rows)
            return;
        region += QRect(m_paddingLeft, m_paddingTop + (absoluteRow - top) * m_cellHeight,
                        m_screen.columns() * m_cellWidth, m_cellHeight);
    };
    for (int row : changes.rows)
        addRow(row);
    addRow(previousCursorRow);
    addRow(m_screen.absoluteRow(m_screen.cursorRow()));
    if (previousTotal != m_screen.totalLines())
        region += QRect(width() - 8, m_paddingTop, 8, rows * m_cellHeight);
    if (region.isEmpty())
        scheduleRender();
    else
        scheduleRender(region);
}

void TerminalWidget::setFontFamily(const QString &family)
{
    if (m_fontFamily == family)
        return;
    hideCompletionPopup();
    m_fontFamily = family;
    updateMetrics();
    recomputeGrid();
    update();
}

void TerminalWidget::setFontSize(int pointSize)
{
    pointSize = qBound(7, pointSize, 32);
    if (pointSize == m_fontSize)
        return;
    hideCompletionPopup();
    m_fontSize = pointSize;
    updateMetrics();
    recomputeGrid();
    update();
}

void TerminalWidget::setScrollbackLimit(int lines)
{
    m_screen.setMaxScrollback(lines);
    if (!m_searchQuery.isEmpty()) {
        updateSearchCache(m_screen.takeRowChanges());
    } else {
        m_screen.takeRowChanges();
        m_searchCacheDirty = true;
        m_searchLineCache.clear();
        m_searchColumnCache.clear();
    }
    m_scrollOffset = qBound(0, m_scrollOffset, m_screen.scrollbackLines());
    update();
}

void TerminalWidget::setCopyOnSelect(bool enabled)
{
    m_copyOnSelect = enabled;
}

void TerminalWidget::resetScreen()
{
    m_screen.reset();
    m_screen.takeRowChanges();
    m_searchCacheDirty = true;
    m_searchLineCache.clear();
    m_searchColumnCache.clear();
    m_scrollOffset = 0;
    m_hasSelection = false;
    m_selecting = false;
    m_lastTitle.clear();
    hideCompletionPopup();
    m_completionModel.clearHistory();
    m_suppressedCompletionPrefix.clear();
    clearSearch();
    recomputeGrid();
    update();
}

void TerminalWidget::sendText(const QByteArray &data)
{
    if (data.isEmpty())
        return;
    hideCompletionPopup();
    scrollToBottom();
    emit inputData(data);
}

void TerminalWidget::scrollToBottom()
{
    if (m_scrollOffset == 0)
        return;
    m_scrollOffset = 0;
    update();
}

void TerminalWidget::applyScroll(int deltaLines)
{
    const int maximum = m_screen.scrollbackLines();
    if (maximum <= 0) {
        m_scrollOffset = 0;
        return;
    }
    const int updated = qBound(0, m_scrollOffset + deltaLines, maximum);
    if (updated == m_scrollOffset)
        return;
    hideCompletionPopup();
    m_scrollOffset = updated;
    update();
}

void TerminalWidget::copySelection()
{
    if (!m_hasSelection)
        return;
    const QString text = selectedText();
    if (text.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(text);
}

void TerminalWidget::pasteClipboard()
{
    QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty())
        return;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text.replace(QLatin1Char('\n'), QLatin1Char('\r'));
    QByteArray data = text.toUtf8();
    if (m_screen.bracketedPaste())
        data = QByteArrayLiteral("\x1b[200~") + data + QByteArrayLiteral("\x1b[201~");
    sendText(data);
}

void TerminalWidget::selectAll()
{
    m_selectionStart = {0, 0};
    const int lastRow = qMax(0, m_screen.totalLines() - 1);
    m_selectionEnd = {lastRow, qMax(0, m_screen.columns() - 1)};
    m_hasSelection = true;
    m_selecting = false;
    update();
}

void TerminalWidget::clearScrollback()
{
    m_screen.clearScrollback();
    if (!m_searchQuery.isEmpty()) {
        updateSearchCache(m_screen.takeRowChanges());
    } else {
        m_screen.takeRowChanges();
        m_searchCacheDirty = true;
    }
    m_scrollOffset = 0;
    if (!m_searchQuery.isEmpty())
        rebuildSearchMatches();
    update();
}

void TerminalWidget::setSearchQuery(const QString &query, bool caseSensitive)
{
    if (m_searchQuery == query && m_searchCaseSensitive == caseSensitive)
        return;
    m_searchQuery = query;
    m_searchCaseSensitive = caseSensitive;
    m_searchCurrent = -1;
    rebuildSearchMatches();
    if (!m_searchMatches.isEmpty())
        scrollToCurrentSearchMatch();
}

bool TerminalWidget::findNextSearchResult(bool backward)
{
    if (m_searchMatches.isEmpty())
        return false;
    if (m_searchCurrent < 0) {
        m_searchCurrent = backward ? m_searchMatches.size() - 1 : 0;
    } else if (backward) {
        m_searchCurrent = (m_searchCurrent - 1 + m_searchMatches.size()) % m_searchMatches.size();
    } else {
        m_searchCurrent = (m_searchCurrent + 1) % m_searchMatches.size();
    }
    scrollToCurrentSearchMatch();
    notifySearchResults();
    return true;
}

void TerminalWidget::clearSearch()
{
    const bool hadSearch = !m_searchQuery.isEmpty() || !m_searchMatches.isEmpty();
    m_searchQuery.clear();
    m_searchMatches.clear();
    m_searchCurrent = -1;
    if (m_searchRefreshTimer)
        m_searchRefreshTimer->stop();
    if (hadSearch)
        notifySearchResults();
    update();
}

void TerminalWidget::scheduleRender()
{
    m_pendingRenderFull = true;
    if (!m_renderTimer) {
        update();
        return;
    }
    if (!m_renderTimer->isActive())
        m_renderTimer->start();
}

void TerminalWidget::scheduleRender(const QRegion &region)
{
    if (region.isEmpty()) {
        scheduleRender();
        return;
    }
    if (!m_renderTimer) {
        update(region);
        return;
    }
    m_pendingRenderRegion += region;
    if (!m_renderTimer->isActive())
        m_renderTimer->start();
}

void TerminalWidget::scheduleSearchRefresh()
{
    if (!m_searchRefreshTimer)
        return;
    // Debounce while output is streaming. Each new chunk postpones the full
    // scrollback scan, so a busy session cannot trigger a scan every 120 ms.
    m_searchRefreshTimer->start(200);
}

void TerminalWidget::ensureSearchCache()
{
    const int total = m_screen.totalLines();
    if (!m_searchCacheDirty && m_searchLineCache.size() == total
        && m_searchColumnCache.size() == total)
        return;
    m_searchLineCache.resize(total);
    for (int row = 0; row < total; ++row)
        m_searchLineCache[row] = m_screen.lineText(row);
    m_searchColumnCache.clear();
    m_searchColumnCache.resize(total);
    m_searchCacheDirty = false;
}

void TerminalWidget::updateSearchCache(const TerminalScreen::RowChanges &changes)
{
    const int total = m_screen.totalLines();
    const bool trimInvalid = changes.trimmedPrefix > m_searchLineCache.size()
                           || changes.trimmedPrefix > m_searchColumnCache.size();
    if (changes.all || trimInvalid || m_searchLineCache.size() > total
        || m_searchColumnCache.size() > total) {
        m_searchCacheDirty = true;
        ensureSearchCache();
        return;
    }

    for (int index = 0; index < changes.trimmedPrefix; ++index) {
        m_searchLineCache.pop_front();
        m_searchColumnCache.pop_front();
    }

    while (m_searchLineCache.size() < total) {
        const int row = static_cast<int>(m_searchLineCache.size());
        m_searchLineCache.push_back(m_screen.lineText(row));
    }
    if (m_searchColumnCache.size() < total)
        m_searchColumnCache.resize(total);

    for (int row : changes.rows) {
        if (row < 0 || row >= total)
            continue;
        m_searchLineCache[row] = m_screen.lineText(row);
        m_searchColumnCache[row].clear();
    }
    m_searchCacheDirty = false;
}


void TerminalWidget::rebuildSearchMatches()
{
    int previousRow = -1;
    int previousColumn = -1;
    if (m_searchCurrent >= 0 && m_searchCurrent < m_searchMatches.size()) {
        previousRow = m_searchMatches.at(m_searchCurrent).row;
        previousColumn = m_searchMatches.at(m_searchCurrent).startColumn;
    }

    m_searchMatches.clear();
    const QString needle = m_searchQuery;
    if (needle.isEmpty()) {
        m_searchCurrent = -1;
        notifySearchResults();
        update();
        return;
    }

    const Qt::CaseSensitivity sensitivity =
        m_searchCaseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const int needleLength = needle.size();
    const int total = m_screen.totalLines();
    ensureSearchCache();
    for (int row = 0; row < total; ++row) {
        const QString &text = m_searchLineCache.at(row);
        int offset = text.isEmpty() ? -1 : text.indexOf(needle, 0, sensitivity);
        if (offset < 0)
            continue;

        // Build and retain the character-to-cell map only for rows that match.
        QVector<int> &cellForCharacter = m_searchColumnCache[row];
        if (cellForCharacter.isEmpty()) {
            const QVector<Cell> &cells = m_screen.lineAt(row);
            cellForCharacter.reserve(text.size());
            for (int col = 0; col < cells.size(); ++col) {
                const Cell &cell = cells.at(col);
                if (cell.width == 0 || cell.ch == 0)
                    continue;
                const int glyphLength = QChar::requiresSurrogates(cell.ch) ? 2 : 1;
                for (int character = 0; character < glyphLength; ++character)
                    cellForCharacter.append(col);
            }
        }

        while (offset >= 0) {
            const int lastIndex = offset + needleLength - 1;
            if (lastIndex < cellForCharacter.size()) {
                const int startColumn = cellForCharacter.at(offset);
                const int endColumn = cellForCharacter.at(lastIndex);
                m_searchMatches.append({row, startColumn, endColumn - startColumn + 1});
            }
            offset = text.indexOf(needle, offset + qMax(1, needleLength), sensitivity);
        }
    }

    m_searchCurrent = -1;
    for (int index = 0; index < m_searchMatches.size(); ++index) {
        if (m_searchMatches.at(index).row == previousRow
            && m_searchMatches.at(index).startColumn == previousColumn) {
            m_searchCurrent = index;
            break;
        }
    }
    if (m_searchCurrent < 0 && !m_searchMatches.isEmpty()) {
        const int visibleTop = m_screen.screenTop() - m_scrollOffset;
        const int visibleBottom = visibleTop + m_screen.rows() - 1;
        for (int index = 0; index < m_searchMatches.size(); ++index) {
            const int row = m_searchMatches.at(index).row;
            if (row >= visibleTop && row <= visibleBottom) {
                m_searchCurrent = index;
                break;
            }
        }
        if (m_searchCurrent < 0)
            m_searchCurrent = m_searchMatches.size() - 1;
    }
    notifySearchResults();
    update();
}

void TerminalWidget::scrollToCurrentSearchMatch()
{
    if (m_searchCurrent < 0 || m_searchCurrent >= m_searchMatches.size()
        || m_screen.isAltScreen()) {
        return;
    }
    const int matchRow = m_searchMatches.at(m_searchCurrent).row;
    const int margin = qMax(1, m_screen.rows() / 3);
    const int desiredTop = qBound(0, matchRow - margin, qMax(0, m_screen.totalLines() - 1));
    m_scrollOffset = qBound(0, m_screen.screenTop() - desiredTop, m_screen.scrollbackLines());
    update();
}

void TerminalWidget::notifySearchResults()
{
    emit searchResultsChanged(m_searchCurrent, m_searchMatches.size());
}

void TerminalWidget::setCompletionCommands(const QStringList &commands)
{
    m_completionModel.setBuiltInCommands(commands);
    m_suppressedCompletionPrefix.clear();
    refreshCompletionPopup(false);
    update();
}

QString TerminalWidget::textBeforeCursor() const
{
    const int row = m_screen.absoluteRow(m_screen.cursorRow());
    if (row < 0)
        return {};

    QString text;
    const int endColumn = qBound(0, m_screen.cursorCol(), m_screen.columns());
    for (int column = 0; column < endColumn; ++column) {
        const Cell &cell = m_screen.cellAt(row, column);
        if (cell.width == 0 || cell.ch == 0)
            continue;
        text.append(QString::fromUcs4(&cell.ch, 1));
    }
    return text;
}

QString TerminalWidget::currentInputLine() const
{
    const QString beforeCursor = textBeforeCursor();
    if (beforeCursor.isEmpty())
        return {};
    const int start = promptCommandStart(beforeCursor, nullptr);
    return beforeCursor.mid(start).trimmed();
}

TerminalWidget::CommandContext TerminalWidget::currentCommandContext() const
{
    CommandContext context;
    if (m_screen.isAltScreen())
        return context;

    const QString beforeCursor = textBeforeCursor();
    if (beforeCursor.isEmpty())
        return context;

    bool promptDetected = false;
    const int start = promptCommandStart(beforeCursor, &promptDetected);
    const QString commandLine = beforeCursor.mid(start);
    if (commandLine.isEmpty() || commandLine.size() > 96)
        return context;
    if (commandLine.at(commandLine.size() - 1).isSpace())
        return context;
    for (const QChar character : commandLine) {
        if (character.isSpace())
            return context;
        if (character == QChar(0x1B) || character.unicode() < 0x20)
            return context;
    }

    context.valid = true;
    context.promptDetected = promptDetected;
    context.prefix = commandLine;
    return context;
}

void TerminalWidget::scheduleCompletionRefresh()
{
    if (m_completionRefreshTimer && !m_completionRefreshTimer->isActive())
        m_completionRefreshTimer->start();
}

void TerminalWidget::refreshCompletionPopup(bool force)
{
    if (!m_completionPopup)
        return;
    if (m_screen.isAltScreen() || m_scrollOffset != 0) {
        hideCompletionPopup();
        return;
    }

    const CommandContext context = currentCommandContext();
    if (!context.valid || context.prefix.isEmpty()) {
        m_suppressedCompletionPrefix.clear();
        hideCompletionPopup();
        return;
    }
    if (!m_suppressedCompletionPrefix.isEmpty()
        && m_suppressedCompletionPrefix != context.prefix) {
        m_suppressedCompletionPrefix.clear();
    }
    if (!force
        && (m_suppressedCompletionPrefix == context.prefix || !context.promptDetected
            || context.prefix.size() < 2)) {
        hideCompletionPopup();
        return;
    }

    const QVector<CommandSuggestion> suggestions =
        m_completionModel.suggest(context.prefix, 8);
    if (suggestions.isEmpty()) {
        hideCompletionPopup();
        return;
    }
    if (!force) {
        for (const CommandSuggestion &suggestion : suggestions) {
            if (suggestion.command.compare(context.prefix, Qt::CaseInsensitive) == 0) {
                // Do not intercept Enter when the user already typed a complete
                // command. Tab/Ctrl+Space can still force the popup open.
                hideCompletionPopup();
                return;
            }
        }
    }

    QString previousCommand;
    if (QListWidgetItem *current = m_completionPopup->currentItem())
        previousCommand = current->data(kCompletionCommandRole).toString();

    m_completionPopup->clear();
    int selectedRow = 0;
    for (int index = 0; index < suggestions.size(); ++index) {
        const CommandSuggestion &suggestion = suggestions.at(index);
        auto *item = new QListWidgetItem(suggestion.command, m_completionPopup);
        item->setData(kCompletionCommandRole, suggestion.command);
        item->setData(kCompletionKindRole,
                      suggestion.source == CommandSuggestionSource::History
                          ? QStringLiteral("历史")
                          : QStringLiteral("常用"));
        item->setToolTip(suggestion.command);
        if (!previousCommand.isEmpty() && suggestion.command == previousCommand)
            selectedRow = index;
    }
    m_completionPopup->setCurrentRow(selectedRow);
    updateCompletionPopupGeometry();
    m_completionPopup->show();
    m_completionPopup->raise();
    m_completionPopup->scrollToItem(m_completionPopup->currentItem(),
                                    QAbstractItemView::EnsureVisible);
}

bool TerminalWidget::showCompletionPopup(bool force)
{
    if (!m_completionPopup)
        return false;
    if (force)
        m_suppressedCompletionPrefix.clear();
    refreshCompletionPopup(force);
    return m_completionPopup->isVisible();
}

bool TerminalWidget::acceptCompletion(int index)
{
    if (!m_completionPopup || index < 0 || index >= m_completionPopup->count())
        return false;
    const CommandContext context = currentCommandContext();
    if (!context.valid || context.prefix.isEmpty())
        return false;
    const QString command =
        m_completionPopup->item(index)->data(kCompletionCommandRole).toString();
    if (command.isEmpty())
        return false;

    QByteArray payload;
    payload.reserve(context.prefix.size() + command.size() + 2);
    for (int character = 0; character < context.prefix.size(); ++character)
        payload.append('\x7f');
    payload.append(command.toUtf8());
    payload.append(' ');

    hideCompletionPopup();
    sendText(payload);
    return true;
}

void TerminalWidget::moveCompletionSelection(int delta)
{
    if (!m_completionPopup || m_completionPopup->count() <= 0)
        return;
    int row = m_completionPopup->currentRow();
    if (row < 0)
        row = 0;
    const int count = m_completionPopup->count();
    row = (row + delta) % count;
    if (row < 0)
        row += count;
    m_completionPopup->setCurrentRow(row);
    if (QListWidgetItem *item = m_completionPopup->currentItem())
        m_completionPopup->scrollToItem(item, QAbstractItemView::EnsureVisible);
}

void TerminalWidget::hideCompletionPopup()
{
    if (m_completionPopup && m_completionPopup->isVisible())
        m_completionPopup->hide();
}

void TerminalWidget::recordCurrentCommand()
{
    const QString line = currentInputLine();
    if (line.isEmpty())
        return;
    m_completionModel.recordCommand(line);
}

void TerminalWidget::updateCompletionPopupGeometry()
{
    if (!m_completionPopup || m_completionPopup->count() <= 0)
        return;
    const int top = m_screen.screenTop() - m_scrollOffset;
    const int cursorAbsoluteRow = m_screen.absoluteRow(m_screen.cursorRow());
    if (cursorAbsoluteRow < top || cursorAbsoluteRow >= top + m_screen.rows()) {
        hideCompletionPopup();
        return;
    }

    const int visibleItems = qMin(8, m_completionPopup->count());
    const int rowHeight = qMax(28, m_completionPopup->sizeHintForRow(0));
    const int popupHeight = visibleItems * rowHeight + 10;
    const int popupWidth = qBound(240, width() / 3, 380);
    const int cursorX = m_paddingLeft + m_screen.cursorCol() * m_cellWidth;
    const int cursorY = m_paddingTop
                        + (cursorAbsoluteRow - top) * m_cellHeight;
    int x = qBound(6, cursorX, qMax(6, width() - popupWidth - 6));
    int y = cursorY + m_cellHeight + 2;
    if (y + popupHeight > height() - m_paddingBottom)
        y = cursorY - popupHeight - 2;
    y = qBound(6, y, qMax(6, height() - popupHeight - 6));
    m_completionPopup->setGeometry(x, y, popupWidth, popupHeight);
}

void TerminalWidget::updateCompletionPopupStyle()
{
    if (!m_completionPopup)
        return;
    const ui::Palette &palette = ui::Theme::instance().palette();
    m_completionPopup->setStyleSheet(
        QStringLiteral(
            "QListWidget#commandCompletionPopup {"
            "  background:%1; border:1px solid %2; border-radius:8px;"
            "  padding:4px; outline:0;"
            "}"
            "QListWidget#commandCompletionPopup::item {"
            "  background:transparent; border:none;"
            "}")
            .arg(palette.elevated.name(), palette.borderStrong.name()));
}

QSize TerminalWidget::sizeHint() const
{
    return QSize(900, 520);
}

QSize TerminalWidget::minimumSizeHint() const
{
    return QSize(320, 160);
}

QString TerminalWidget::selectedText() const
{
    if (!m_hasSelection)
        return {};
    SelectionPoint start = m_selectionStart;
    SelectionPoint end = m_selectionEnd;
    if (end.row < start.row || (end.row == start.row && end.col < start.col))
        std::swap(start, end);
    return m_screen.textRange(start.row, start.col, end.row, end.col);
}

bool TerminalWidget::hasSelection() const
{
    return m_hasSelection && (m_selectionStart.row != m_selectionEnd.row
                              || m_selectionStart.col != m_selectionEnd.col);
}

QColor TerminalWidget::resolveColor(quint32 color, bool foreground) const
{
    const ui::Palette &palette = ui::Theme::instance().palette();
    if (color == DefaultColor)
        return foreground ? palette.terminalForeground : palette.terminalBackground;
    if (color & RgbColorFlag) {
        return QColor(static_cast<int>((color >> 16) & 0xFF), static_cast<int>((color >> 8) & 0xFF),
                      static_cast<int>(color & 0xFF));
    }
    return ansiColors().at(static_cast<size_t>(color & PaletteColorMask));
}

const std::array<QColor, 256> &TerminalWidget::ansiColors() const
{
    if (m_ansiColorCacheValid)
        return m_ansiColorCache;

    const ui::Palette &palette = ui::Theme::instance().palette();
    for (int index = 0; index < 16 && index < palette.ansi.size(); ++index)
        m_ansiColorCache[static_cast<size_t>(index)] = palette.ansi.at(index);
    static const int levels[] = {0, 95, 135, 175, 215, 255};
    for (int index = 16; index < 232; ++index) {
        const int n = index - 16;
        m_ansiColorCache[static_cast<size_t>(index)] =
            QColor(levels[n / 36], levels[(n / 6) % 6], levels[n % 6]);
    }
    for (int index = 232; index < 256; ++index) {
        const int gray = 8 + (index - 232) * 10;
        m_ansiColorCache[static_cast<size_t>(index)] = QColor(gray, gray, gray);
    }
    m_ansiColorCacheValid = true;
    return m_ansiColorCache;
}

QColor TerminalWidget::blended(const QColor &color, int alpha) const
{
    QColor copy = color;
    copy.setAlpha(alpha);
    return copy;
}

int TerminalWidget::selectionRowAt(int y) const
{
    const int contentHeight = m_screen.rows() * m_cellHeight;
    const int localY = qBound(0, y - m_paddingTop, qMax(0, contentHeight - 1));
    const int screenRow = localY / qMax(1, m_cellHeight);
    const int absolute = m_screen.screenTop() - m_scrollOffset + screenRow;
    return qBound(0, absolute, qMax(0, m_screen.totalLines() - 1));
}

QRect TerminalWidget::cursorRect() const
{
    if (m_scrollOffset != 0 || !m_screen.cursorVisible())
        return {};
    const int top = m_screen.screenTop() - m_scrollOffset;
    const int absoluteRow = m_screen.absoluteRow(m_screen.cursorRow());
    if (absoluteRow < top || absoluteRow >= top + m_screen.rows())
        return {};

    const int screenRow = absoluteRow - top;
    const int column = qBound(0, m_screen.cursorCol(), m_screen.columns() - 1);
    const Cell &cell = m_screen.cellAt(absoluteRow, column);
    const int width = qMax(1, static_cast<int>(cell.width));
    const QRect contentRect(m_paddingLeft, m_paddingTop, m_screen.columns() * m_cellWidth,
                            m_screen.rows() * m_cellHeight);
    QRect rect(m_paddingLeft + column * m_cellWidth, m_paddingTop + screenRow * m_cellHeight,
               width * m_cellWidth, m_cellHeight);
    return rect.adjusted(-1, -1, 1, 1).intersected(contentRect);
}
int TerminalWidget::selectionColumnAt(int x) const
{
    const int contentWidth = m_screen.columns() * m_cellWidth;
    const int localX = qBound(0, x - m_paddingLeft, qMax(0, contentWidth - 1));
    return qBound(0, localX / qMax(1, m_cellWidth), qMax(0, m_screen.columns() - 1));
}

void TerminalWidget::moveSelectionTo(const QPoint &position)
{
    if (!m_selecting)
        return;
    if (position.y() < m_paddingTop) {
        applyScroll(1);
        m_selectionEnd = {m_screen.screenTop() - m_scrollOffset, 0};
        m_hasSelection = true;
        update();
        return;
    }
    if (position.y() > height() - m_paddingBottom) {
        applyScroll(-1);
        m_selectionEnd = {m_screen.screenTop() - m_scrollOffset + m_screen.rows() - 1,
                          m_screen.columns() - 1};
        m_hasSelection = true;
        update();
        return;
    }
    m_selectionEnd = {selectionRowAt(position.y()), selectionColumnAt(position.x())};
    m_hasSelection = m_selectionStart.row != m_selectionEnd.row
                     || m_selectionStart.col != m_selectionEnd.col;
    update();
}

void TerminalWidget::paintEvent(QPaintEvent *event)
{
    const ui::Palette &palette = ui::Theme::instance().palette();
    QPainter painter(this);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.fillRect(rect(), palette.terminalBackground);

    painter.setFont(m_baseFont);
    painter.setClipRect(QRect(m_paddingLeft, m_paddingTop,
                              m_screen.columns() * m_cellWidth, m_screen.rows() * m_cellHeight));

    const int top = m_screen.screenTop() - m_scrollOffset;
    const int rows = m_screen.rows();
    const int columns = m_screen.columns();
    const QRectF contentRect(m_paddingLeft, m_paddingTop, columns * m_cellWidth, rows * m_cellHeight);

    const QRect viewportRect(m_paddingLeft, m_paddingTop, columns * m_cellWidth, rows * m_cellHeight);
    const QRect paintRect = event ? event->rect().intersected(viewportRect) : viewportRect;
    const int firstPaintRow = paintRect.isEmpty()
                                 ? 1
                                 : qBound(0, (paintRect.top() - m_paddingTop) / m_cellHeight, rows - 1);
    const int lastPaintRow = paintRect.isEmpty()
                                ? 0
                                : qBound(firstPaintRow, (paintRect.bottom() - m_paddingTop) / m_cellHeight, rows - 1);

    SelectionPoint selStart = m_selectionStart;
    SelectionPoint selEnd = m_selectionEnd;
    if (selEnd.row < selStart.row || (selEnd.row == selStart.row && selEnd.col < selStart.col))
        std::swap(selStart, selEnd);

    for (int row = firstPaintRow; row <= lastPaintRow; ++row) {
        const int absoluteRow = top + row;
        if (absoluteRow < 0 || absoluteRow >= m_screen.totalLines())
            continue;
        const qreal y = m_paddingTop + row * m_cellHeight;
        const QVector<Cell> &rowCells = m_screen.lineAt(absoluteRow);
        const int cellCount = qMin(columns, static_cast<int>(rowCells.size()));

        for (int col = 0; col < cellCount; ++col) {
            const Cell &cell = rowCells.at(col);
            if (cell.width == 0)
                continue;
            const int width = qMax(1, static_cast<int>(cell.width));
            if (cell.flags & Inverse) {
                const QColor background = resolveColor(cell.fg, true);
                if (background != palette.terminalBackground) {
                    painter.fillRect(QRectF(m_paddingLeft + col * m_cellWidth, y,
                                            width * m_cellWidth, m_cellHeight),
                                     background);
                }
            } else if (cell.bg != DefaultColor) {
                painter.fillRect(QRectF(m_paddingLeft + col * m_cellWidth, y,
                                        width * m_cellWidth, m_cellHeight),
                                 resolveColor(cell.bg, false));
            }
            if (col + width - 1 < cellCount && width == 2)
                ++col;
        }

        if (m_hasSelection && absoluteRow >= selStart.row && absoluteRow <= selEnd.row) {
            const int from = absoluteRow == selStart.row ? selStart.col : 0;
            const int to = absoluteRow == selEnd.row ? selEnd.col : columns - 1;
            if (to >= from) {
                const QRectF selectionRect(m_paddingLeft + from * m_cellWidth, y,
                                           (to - from + 1) * m_cellWidth, m_cellHeight);
                painter.fillRect(selectionRect.intersected(contentRect),
                                 blended(palette.terminalSelection, 170));
            }
        }

        const auto firstMatch = std::lower_bound(
            m_searchMatches.cbegin(), m_searchMatches.cend(), absoluteRow,
            [](const SearchMatch &match, int row) { return match.row < row; });
        for (auto matchIt = firstMatch;
             matchIt != m_searchMatches.cend() && matchIt->row == absoluteRow; ++matchIt) {
            const SearchMatch &match = *matchIt;
            const bool current = (matchIt - m_searchMatches.cbegin()) == m_searchCurrent;
            const QColor color = current ? palette.warning : palette.terminalSelection;
            const QRectF matchRect(m_paddingLeft + match.startColumn * m_cellWidth, y,
                                   match.columnCount * m_cellWidth, m_cellHeight);
            painter.fillRect(matchRect.intersected(contentRect), blended(color, current ? 135 : 75));
        }

        const auto fontForStyle = [this](int style) -> const QFont & {
            switch (style) {
            case 1:
                return m_boldFont;
            case 2:
                return m_italicFont;
            case 3:
                return m_boldItalicFont;
            default:
                return m_baseFont;
            }
        };

        int runStyle = -1;
        QColor runColor;
        QString textRun;
        textRun.reserve(64);
        int runColumns = 0;
        bool runUnderline = false;
        bool runStrike = false;
        qreal runX = 0.0;
        const auto flushRun = [&] {
            if (textRun.isEmpty())
                return;
            painter.setFont(fontForStyle(runStyle));
            painter.setPen(runColor);
            painter.drawText(QPointF(runX, y + m_ascent), textRun);
            if (runUnderline) {
                painter.setPen(QPen(runColor, 1.0));
                painter.drawLine(QPointF(runX, y + m_cellHeight - 2.0),
                                 QPointF(runX + runColumns * m_cellWidth,
                                         y + m_cellHeight - 2.0));
            }
            if (runStrike) {
                painter.setPen(QPen(runColor, 1.0));
                painter.drawLine(QPointF(runX, y + m_cellHeight * 0.55),
                                 QPointF(runX + runColumns * m_cellWidth,
                                         y + m_cellHeight * 0.55));
            }
            textRun.clear();
            runColumns = 0;
        };

        for (int col = 0; col < cellCount; ++col) {
            const Cell &cell = rowCells.at(col);
            if (cell.width == 0 || cell.ch == 0)
                continue;
            const int width = qMax(1, static_cast<int>(cell.width));
            QColor foreground = cell.fg == DefaultColor ? palette.terminalForeground
                                                        : resolveColor(cell.fg, true);
            QColor background;
            if (cell.flags & Inverse) {
                background = cell.bg == DefaultColor ? palette.terminalBackground
                                                     : resolveColor(cell.bg, false);
                std::swap(foreground, background);
            }
            if (cell.flags & Dim)
                foreground = blended(foreground, 155);
            if (cell.flags & Hidden) {
                if (!(cell.flags & Inverse)) {
                    background = cell.bg == DefaultColor ? palette.terminalBackground
                                                         : resolveColor(cell.bg, false);
                }
                foreground = background;
            }

            int style = 0;
            if (cell.flags & Bold)
                style |= 1;
            if (cell.flags & Italic)
                style |= 2;
            const bool underline = cell.flags & Underline;
            const bool strike = cell.flags & Strike;
            const qreal x = m_paddingLeft + col * m_cellWidth;

            if (width != 1 || cell.ch > 0xFFFF) {
                flushRun();
                painter.setFont(fontForStyle(style));
                painter.setPen(foreground);
                painter.drawText(QPointF(x, y + m_ascent), QString::fromUcs4(&cell.ch, 1));
                if (underline) {
                    painter.setPen(QPen(foreground, 1.0));
                    painter.drawLine(QPointF(x, y + m_cellHeight - 2.0),
                                     QPointF(x + width * m_cellWidth, y + m_cellHeight - 2.0));
                }
                if (strike) {
                    painter.setPen(QPen(foreground, 1.0));
                    painter.drawLine(QPointF(x, y + m_cellHeight * 0.55),
                                     QPointF(x + width * m_cellWidth, y + m_cellHeight * 0.55));
                }
                if (width == 2)
                    ++col;
                continue;
            }

            if (!textRun.isEmpty()
                && (style != runStyle || foreground != runColor || underline != runUnderline
                    || strike != runStrike)) {
                flushRun();
            }
            if (textRun.isEmpty()) {
                runStyle = style;
                runColor = foreground;
                runUnderline = underline;
                runStrike = strike;
                runX = x;
            }
            textRun.append(QChar(static_cast<char16_t>(cell.ch)));
            ++runColumns;
        }
        flushRun();
    }

    if (m_scrollOffset == 0 && m_screen.cursorVisible()) {
        const int cursorRow = m_screen.absoluteRow(m_screen.cursorRow());
        const int cursorScreenRow = cursorRow - top;
        if (cursorRow >= top && cursorRow < top + rows && cursorScreenRow >= firstPaintRow
            && cursorScreenRow <= lastPaintRow) {
            const int screenRow = cursorRow - top;
            const int col = qBound(0, m_screen.cursorCol(), columns - 1);
            const Cell &cell = m_screen.cellAt(cursorRow, col);
            const int width = qMax(1, static_cast<int>(cell.width));
            const qreal x = m_paddingLeft + col * m_cellWidth;
            const qreal y = m_paddingTop + screenRow * m_cellHeight;
            const QRectF cursorRect(x, y, width * m_cellWidth, m_cellHeight);

            if (m_focused && m_cursorOn) {
                painter.fillRect(cursorRect, blended(palette.terminalCursor, 235));
                if (cell.ch != 0 && cell.width != 0) {
                    QFont cursorFont = m_baseFont;
                    if (cell.flags & Bold)
                        cursorFont.setBold(true);
                    if (cell.flags & Italic)
                        cursorFont.setItalic(true);
                    painter.setFont(cursorFont);
                    painter.setPen(palette.terminalBackground);
                    painter.drawText(QPointF(x, y + m_ascent), QString::fromUcs4(&cell.ch, 1));
                }
            } else if (!m_focused) {
                painter.setPen(QPen(blended(palette.terminalForeground, 150), 1.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawRect(cursorRect.adjusted(0.5, 0.5, -0.5, -0.5));
            }
        }
    }

    painter.setClipping(false);

    if (m_scrollOffset > 0) {
        const QString badgeText = QStringLiteral("回滚 %1 行").arg(m_scrollOffset);
        QFont badgeFont = ui::Theme::instance().uiFont(8.5);
        const QFontMetrics badgeMetrics(badgeFont);
        const int badgeWidth = badgeMetrics.horizontalAdvance(badgeText) + 18;
        const QRectF badgeRect(width() - badgeWidth - 16, m_paddingTop + 4, badgeWidth, 22);
        painter.setFont(badgeFont);
        painter.setPen(QPen(blended(palette.borderStrong, 160), 1));
        painter.setBrush(blended(palette.elevated, 235));
        painter.drawRoundedRect(badgeRect, 7, 7);
        painter.setPen(palette.textMuted);
        painter.drawText(badgeRect, Qt::AlignCenter, badgeText);
    }

    if (m_screen.scrollbackLines() > 0) {
        const qreal trackTop = m_paddingTop + 4;
        const qreal trackHeight = rows * m_cellHeight - 8;
        const qreal ratio = static_cast<qreal>(rows) / static_cast<qreal>(m_screen.totalLines());
        const qreal thumbHeight = qMax<qreal>(24, trackHeight * ratio);
        const qreal scrollRange = qMax(1, m_screen.totalLines() - rows);
        const qreal position = static_cast<qreal>(m_screen.screenTop() - m_scrollOffset) / scrollRange;
        const qreal thumbTop = trackTop + position * (trackHeight - thumbHeight);
        painter.setPen(Qt::NoPen);
        painter.setBrush(blended(palette.textMuted, 42));
        painter.drawRoundedRect(QRectF(width() - 7, trackTop, 3, trackHeight), 1.5, 1.5);
        painter.setBrush(blended(palette.textMuted, 130));
        painter.drawRoundedRect(QRectF(width() - 7, thumbTop, 3, thumbHeight), 1.5, 1.5);
    }
}

void TerminalWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    hideCompletionPopup();
    recomputeGrid();
    if (!m_searchQuery.isEmpty())
        scheduleSearchRefresh();
}

void TerminalWidget::keyPressEvent(QKeyEvent *event)
{
    const Qt::KeyboardModifiers modifiers = event->modifiers();
    const bool control = modifiers.testFlag(Qt::ControlModifier);
    const bool shift = modifiers.testFlag(Qt::ShiftModifier);
    const bool alt = modifiers.testFlag(Qt::AltModifier);
    const int key = event->key();

    if ((control && shift && key == Qt::Key_C) || (control && key == Qt::Key_Insert)) {
        copySelection();
        event->accept();
        return;
    }
    if ((control && shift && key == Qt::Key_V) || (shift && key == Qt::Key_Insert)) {
        pasteClipboard();
        event->accept();
        return;
    }
    if (control && (key == Qt::Key_Plus || key == Qt::Key_Equal)) {
        emit fontSizeChangeRequested(qMin(32, m_fontSize + 1));
        event->accept();
        return;
    }
    if (control && key == Qt::Key_Minus) {
        emit fontSizeChangeRequested(qMax(7, m_fontSize - 1));
        event->accept();
        return;
    }
    if (control && key == Qt::Key_0) {
        emit fontSizeChangeRequested(11);
        event->accept();
        return;
    }

    if (m_completionPopup && m_completionPopup->isVisible()) {
        if (key == Qt::Key_Down || key == Qt::Key_Up) {
            moveCompletionSelection(key == Qt::Key_Down ? 1 : -1);
            event->accept();
            return;
        }
        if (key == Qt::Key_PageDown || key == Qt::Key_PageUp) {
            moveCompletionSelection(key == Qt::Key_PageDown ? 5 : -5);
            event->accept();
            return;
        }
        if (key == Qt::Key_Tab || key == Qt::Key_Return || key == Qt::Key_Enter) {
            int row = m_completionPopup->currentRow();
            if (row < 0)
                row = 0;
            if (acceptCompletion(row)) {
                event->accept();
                return;
            }
        }
        if (key == Qt::Key_Escape) {
            const CommandContext context = currentCommandContext();
            m_suppressedCompletionPrefix = context.prefix;
            hideCompletionPopup();
            event->accept();
            return;
        }
        hideCompletionPopup();
    }

    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        recordCurrentCommand();
        sendText(QByteArrayLiteral("\r"));
        event->accept();
        return;
    }
    if (key == Qt::Key_Backspace) {
        sendText(QByteArrayLiteral("\x7f"));
        event->accept();
        return;
    }
    if (key == Qt::Key_Tab) {
        if (!shift && !alt && showCompletionPopup(true)) {
            event->accept();
            return;
        }
        sendText(QByteArrayLiteral("\t"));
        event->accept();
        return;
    }
    if (key == Qt::Key_Escape) {
        sendText(QByteArrayLiteral("\x1b"));
        event->accept();
        return;
    }

    if (control && !shift && !alt && key >= Qt::Key_A && key <= Qt::Key_Z) {
        const char controlCode = static_cast<char>(key - Qt::Key_A + 1);
        sendText(QByteArray(1, controlCode));
        event->accept();
        return;
    }
    if (control && !shift && !alt && key == Qt::Key_Space) {
        if (showCompletionPopup(true)) {
            event->accept();
            return;
        }
        sendText(QByteArray(1, '\0'));
        event->accept();
        return;
    }

    const QByteArray sequence = keySequence(key, m_screen.applicationCursorKeys());
    if (!sequence.isEmpty()) {
        QByteArray result = sequence;
        if (shift && key >= Qt::Key_F1 && key <= Qt::Key_F4) {
            // Shift+F1..F4 are not standard; pass the base sequence.
        }
        sendText(result);
        event->accept();
        return;
    }

    QString text = event->text();
    if (text.isEmpty())
        return;
    if (control && !alt) {
        if (text.size() == 1 && static_cast<unsigned char>(text.at(0).toLatin1()) < 0x20) {
            sendText(text.toUtf8());
            event->accept();
        }
        return;
    }

    QByteArray payload = text.toUtf8();
    if (alt && !payload.isEmpty())
        payload.prepend('\x1b');
    sendText(payload);
    event->accept();
}

void TerminalWidget::inputMethodEvent(QInputMethodEvent *event)
{
    if (!event->commitString().isEmpty()) {
        sendText(event->commitString().toUtf8());
        event->accept();
        return;
    }
    event->ignore();
}

QVariant TerminalWidget::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImEnabled)
        return true;
    if (query == Qt::ImCursorRectangle) {
        const int col = qBound(0, m_screen.cursorCol(), m_screen.columns() - 1);
        const int row = qBound(0, m_screen.cursorRow(), m_screen.rows() - 1);
        return QRectF(m_paddingLeft + col * m_cellWidth, m_paddingTop + row * m_cellHeight,
                      m_cellWidth, m_cellHeight);
    }
    return QWidget::inputMethodQuery(query);
}

void TerminalWidget::mousePressEvent(QMouseEvent *event)
{
    hideCompletionPopup();
    if (event->button() == Qt::LeftButton) {
        setFocus(Qt::MouseFocusReason);
        const SelectionPoint point{selectionRowAt(event->position().toPoint().y()),
                                   selectionColumnAt(event->position().toPoint().x())};
        if (event->modifiers().testFlag(Qt::ShiftModifier) && m_hasSelection) {
            m_selectionEnd = point;
        } else {
            m_selectionStart = point;
            m_selectionEnd = point;
            m_hasSelection = false;
        }
        m_selecting = true;
        m_mouseDragged = false;
        update();
    }
    QWidget::mousePressEvent(event);
}

void TerminalWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_selecting && event->buttons().testFlag(Qt::LeftButton)) {
        m_mouseDragged = true;
        moveSelectionTo(event->position().toPoint());
    }
    QWidget::mouseMoveEvent(event);
}

void TerminalWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_selecting) {
        m_selecting = false;
        m_hasSelection = hasSelection();
        if (m_hasSelection && m_copyOnSelect && m_mouseDragged)
            copySelection();
        update();
    }
    QWidget::mouseReleaseEvent(event);
}

void TerminalWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    const int row = selectionRowAt(event->position().toPoint().y());
    int col = selectionColumnAt(event->position().toPoint().x());
    const int columns = m_screen.columns();

    const Cell &cell = m_screen.cellAt(row, col);
    const QChar character = cell.ch != 0 ? QChar(static_cast<char16_t>(cell.ch)) : QChar(QLatin1Char(' '));
    const bool wordChar = character.isLetterOrNumber() || character == QLatin1Char('_')
                          || character == QLatin1Char('-') || character == QLatin1Char('.')
                          || character == QLatin1Char('/');
    int start = col;
    int end = col;
    if (wordChar) {
        while (start > 0) {
            const Cell &previous = m_screen.cellAt(row, start - 1);
            const QChar prevChar = previous.ch != 0 ? QChar(static_cast<char16_t>(previous.ch)) : QChar();
            if (!(prevChar.isLetterOrNumber() || prevChar == QLatin1Char('_') || prevChar == QLatin1Char('-')
                  || prevChar == QLatin1Char('.') || prevChar == QLatin1Char('/'))) {
                break;
            }
            --start;
        }
        while (end + 1 < columns) {
            const Cell &next = m_screen.cellAt(row, end + 1);
            const QChar nextChar = next.ch != 0 ? QChar(static_cast<char16_t>(next.ch)) : QChar();
            if (!(nextChar.isLetterOrNumber() || nextChar == QLatin1Char('_') || nextChar == QLatin1Char('-')
                  || nextChar == QLatin1Char('.') || nextChar == QLatin1Char('/'))) {
                break;
            }
            ++end;
        }
    }
    m_selectionStart = {row, start};
    m_selectionEnd = {row, end};
    m_hasSelection = true;
    m_selecting = false;
    if (m_copyOnSelect)
        copySelection();
    update();
    event->accept();
}

void TerminalWidget::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        emit fontSizeChangeRequested(event->angleDelta().y() > 0 ? qMin(32, m_fontSize + 1)
                                                                : qMax(7, m_fontSize - 1));
        event->accept();
        return;
    }

    int lines = 0;
    if (!event->angleDelta().isNull())
        lines = event->angleDelta().y() / 120 * 3;
    else if (!event->pixelDelta().isNull())
        lines = event->pixelDelta().y() / qMax(1, m_cellHeight);
    if (lines == 0) {
        event->ignore();
        return;
    }
    applyScroll(lines);
    event->accept();
}

void TerminalWidget::focusInEvent(QFocusEvent *event)
{
    m_focused = true;
    m_cursorOn = true;
    m_blinkTimer->start();
    update();
    QWidget::focusInEvent(event);
}

void TerminalWidget::focusOutEvent(QFocusEvent *event)
{
    m_focused = false;
    hideCompletionPopup();
    m_blinkTimer->stop();
    m_cursorOn = true;
    update();
    QWidget::focusOutEvent(event);
}

bool TerminalWidget::focusNextPrevChild(bool next)
{
    Q_UNUSED(next);
    // Tab and Shift+Tab are terminal input.  Without this override QWidget's
    // default event handling runs focus traversal before keyPressEvent, so a
    // real Tab press moves focus to the toolbar instead of reaching the shell.
    return false;
}

void TerminalWidget::contextMenuEvent(QContextMenuEvent *event)
{
    hideCompletionPopup();
    showTerminalMenu(event->globalPos());
    event->accept();
}

void TerminalWidget::showTerminalMenu(const QPoint &globalPosition)
{
    QMenu menu(this);
    QAction *copyAction = menu.addAction(QStringLiteral("复制"));
    copyAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
    copyAction->setEnabled(hasSelection());
    QAction *pasteAction = menu.addAction(QStringLiteral("粘贴"));
    pasteAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    QAction *selectAllAction = menu.addAction(QStringLiteral("全选"));
    QAction *searchAction = menu.addAction(QStringLiteral("查找…"));
    searchAction->setShortcut(QKeySequence::Find);
    QAction *completionAction = menu.addAction(QStringLiteral("补全命令"));
    completionAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Space));
    menu.addSeparator();
    QAction *clearAction = menu.addAction(QStringLiteral("清空回滚缓冲"));
    clearAction->setEnabled(m_screen.scrollbackLines() > 0);
    menu.addSeparator();
    QAction *zoomInAction = menu.addAction(QStringLiteral("放大字体"));
    QAction *zoomOutAction = menu.addAction(QStringLiteral("缩小字体"));
    QAction *resetZoomAction = menu.addAction(QStringLiteral("重置字号"));

    QAction *chosen = menu.exec(globalPosition);
    if (!chosen)
        return;
    if (chosen == copyAction)
        copySelection();
    else if (chosen == pasteAction)
        pasteClipboard();
    else if (chosen == selectAllAction)
        selectAll();
    else if (chosen == searchAction)
        emit searchRequested();
    else if (chosen == completionAction)
        showCompletionPopup(true);
    else if (chosen == clearAction)
        clearScrollback();
    else if (chosen == zoomInAction)
        emit fontSizeChangeRequested(qMin(32, m_fontSize + 1));
    else if (chosen == zoomOutAction)
        emit fontSizeChangeRequested(qMax(7, m_fontSize - 1));
    else if (chosen == resetZoomAction)
        emit fontSizeChangeRequested(11);
}

void TerminalWidget::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
}

} // namespace nyan::term
