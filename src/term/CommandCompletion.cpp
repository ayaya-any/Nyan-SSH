#include "term/CommandCompletion.h"

#include <QRegularExpression>

#include <algorithm>
#include <utility>

namespace nyan::term {
namespace {

constexpr int kMaxHistoryEntries = 1000;

bool isSubsequence(const QString &needle, const QString &haystack)
{
    if (needle.isEmpty())
        return true;
    int index = 0;
    for (const QChar character : haystack) {
        if (character.toCaseFolded() == needle.at(index).toCaseFolded()) {
            if (++index == needle.size())
                return true;
        }
    }
    return false;
}

QString firstCommandWord(const QString &commandLine)
{
    const QString trimmed = commandLine.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
        return {};
    const QStringList tokens = trimmed.split(QRegularExpression(QStringLiteral("\\s+")),
                                             Qt::SkipEmptyParts);
    static const QRegularExpression assignment(
        QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*="));
    for (const QString &token : tokens) {
        if (assignment.match(token).hasMatch())
            continue;
        return token;
    }
    return {};
}

struct Candidate {
    QString command;
    CommandSuggestionSource source = CommandSuggestionSource::BuiltIn;
    int matchRank = 0;
    int usageCount = 0;
    quint64 lastUsedOrder = 0;
};

} // namespace

void CommandCompletionModel::setBuiltInCommands(const QStringList &commands)
{
    m_builtInCommands.clear();
    for (const QString &command : commands) {
        const QString trimmed = command.trimmed();
        if (!trimmed.isEmpty())
            m_builtInCommands.append(trimmed);
    }
    m_builtInCommands.removeDuplicates();
}

void CommandCompletionModel::recordCommand(const QString &commandLine)
{
    const QString command = firstCommandWord(commandLine);
    if (command.isEmpty())
        return;

    const QString key = command.toCaseFolded();
    auto it = m_history.find(key);
    if (it == m_history.end()) {
        if (m_history.size() >= kMaxHistoryEntries) {
            auto oldest = std::min_element(
                m_history.begin(), m_history.end(),
                [](const auto &a, const auto &b) {
                    return a.lastUsedOrder < b.lastUsedOrder;
                });
            if (oldest != m_history.end())
                m_history.erase(oldest);
        }
        HistoryEntry entry;
        entry.command = command;
        entry.usageCount = 1;
        entry.lastUsedOrder = m_nextOrder++;
        m_history.insert(key, entry);
        return;
    }
    it->usageCount += 1;
    it->lastUsedOrder = m_nextOrder++;
}

QVector<CommandSuggestion> CommandCompletionModel::suggest(const QString &prefix, int limit) const
{
    if (limit <= 0)
        return {};

    const QString needle = prefix.trimmed();
    QHash<QString, Candidate> candidates;
    candidates.reserve(m_builtInCommands.size() + m_history.size());
    const auto insertBuiltIn = [&candidates](const QString &command) {
        const QString key = command.toCaseFolded();
        if (candidates.contains(key))
            return;
        Candidate candidate;
        candidate.command = command;
        candidate.source = CommandSuggestionSource::BuiltIn;
        candidates.insert(key, candidate);
    };

    for (const QString &command : m_builtInCommands)
        insertBuiltIn(command);
    for (auto it = m_history.cbegin(); it != m_history.cend(); ++it) {
        Candidate candidate;
        candidate.command = it->command;
        candidate.source = CommandSuggestionSource::History;
        candidate.usageCount = it->usageCount;
        candidate.lastUsedOrder = it->lastUsedOrder;
        candidates.insert(it.key(), candidate);
    }

    QVector<Candidate> matched;
    matched.reserve(candidates.size());
    for (const Candidate &candidate : std::as_const(candidates)) {
        int matchRank = -1;
        if (candidate.command.startsWith(needle, Qt::CaseInsensitive)) {
            matchRank = 0;
        } else if (isSubsequence(needle, candidate.command)) {
            matchRank = 1;
        }
        if (matchRank < 0)
            continue;
        Candidate copy = candidate;
        copy.matchRank = matchRank;
        matched.append(copy);
    }

    std::sort(matched.begin(), matched.end(), [](const Candidate &left, const Candidate &right) {
        if (left.matchRank != right.matchRank)
            return left.matchRank < right.matchRank;
        if (left.source != right.source)
            return left.source == CommandSuggestionSource::History;
        if (left.usageCount != right.usageCount)
            return left.usageCount > right.usageCount;
        if (left.lastUsedOrder != right.lastUsedOrder)
            return left.lastUsedOrder > right.lastUsedOrder;
        if (left.command.size() != right.command.size())
            return left.command.size() < right.command.size();
        return QString::compare(left.command, right.command, Qt::CaseInsensitive) < 0;
    });

    QVector<CommandSuggestion> result;
    result.reserve(qMin(limit, matched.size()));
    for (int index = 0; index < matched.size() && index < limit; ++index) {
        const Candidate &candidate = matched.at(index);
        result.append({candidate.command, candidate.source, candidate.usageCount});
    }
    return result;
}

void CommandCompletionModel::clearHistory()
{
    m_history.clear();
    m_nextOrder = 1;
}

} // namespace nyan::term
