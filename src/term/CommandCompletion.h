#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

namespace nyan::term {

enum class CommandSuggestionSource {
    BuiltIn,
    History,
};

struct CommandSuggestion {
    QString command;
    CommandSuggestionSource source = CommandSuggestionSource::BuiltIn;
    int usageCount = 0;
};

/// Session-local command-name completion.  It combines a curated command list
/// with the commands executed in the current session; history entries outrank
/// built-ins and are de-duplicated case-insensitively.
class CommandCompletionModel {
public:
    void setBuiltInCommands(const QStringList &commands);
    const QStringList &builtInCommands() const { return m_builtInCommands; }

    /// Records the first command word of an executed command line.
    void recordCommand(const QString &commandLine);

    /// Returns prefix matches first, followed by subsequence/fuzzy matches.
    QVector<CommandSuggestion> suggest(const QString &prefix, int limit = 8) const;

    void clearHistory();
    int historySize() const { return m_history.size(); }

private:
    struct HistoryEntry {
        QString command;
        int usageCount = 0;
        quint64 lastUsedOrder = 0;
    };

    struct Candidate {
        QString command;
        CommandSuggestionSource source = CommandSuggestionSource::BuiltIn;
        int matchRank = 0;
        int usageCount = 0;
        quint64 lastUsedOrder = 0;
    };

    void rebuildCandidates();

    QStringList m_builtInCommands;
    QHash<QString, HistoryEntry> m_history;
    QVector<Candidate> m_candidates;
    quint64 m_nextOrder = 1;
};

} // namespace nyan::term
