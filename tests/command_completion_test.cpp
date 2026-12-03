#include "term/CommandCompletion.h"

#include <QtTest>

using namespace nyan::term;

class CommandCompletionTests : public QObject {
    Q_OBJECT
private slots:
    void prefixMatchesBeforeFuzzyMatches()
    {
        CommandCompletionModel model;
        model.setBuiltInCommands({QStringLiteral("git"), QStringLiteral("grep"),
                                  QStringLiteral("docker"), QStringLiteral("go")});

        const QVector<CommandSuggestion> prefix = model.suggest(QStringLiteral("gi"), 8);
        QCOMPARE(prefix.size(), 1);
        QCOMPARE(prefix.at(0).command, QStringLiteral("git"));

        const QVector<CommandSuggestion> fuzzy = model.suggest(QStringLiteral("dkr"), 8);
        QCOMPARE(fuzzy.size(), 1);
        QCOMPARE(fuzzy.at(0).command, QStringLiteral("docker"));
    }

    void historyRanksBeforeBuiltInsAndDeduplicates()
    {
        CommandCompletionModel model;
        model.setBuiltInCommands({QStringLiteral("git"), QStringLiteral("grep"),
                                  QStringLiteral("go")});
        model.recordCommand(QStringLiteral("grep --color=auto"));
        model.recordCommand(QStringLiteral("go build"));

        const QVector<CommandSuggestion> suggestions = model.suggest(QStringLiteral("g"), 8);
        QVERIFY(suggestions.size() >= 3);
        QCOMPARE(suggestions.at(0).command, QStringLiteral("go"));
        QCOMPARE(suggestions.at(1).command, QStringLiteral("grep"));
        QCOMPARE(suggestions.at(2).command, QStringLiteral("git"));

        model.recordCommand(QStringLiteral("git status"));
        const QVector<CommandSuggestion> deduped = model.suggest(QStringLiteral("git"), 8);
        QCOMPARE(deduped.size(), 1);
        QCOMPARE(deduped.at(0).command, QStringLiteral("git"));
    }

    void recordsOnlyTheFirstCommandWord()
    {
        CommandCompletionModel model;
        model.setBuiltInCommands({QStringLiteral("docker"), QStringLiteral("git")});
        model.recordCommand(QStringLiteral("docker ps -a"));
        model.recordCommand(QStringLiteral("  "));
        model.recordCommand(QStringLiteral("git commit -m 'message with spaces'"));

        const QVector<CommandSuggestion> docker = model.suggest(QStringLiteral("doc"), 8);
        QCOMPARE(docker.size(), 1);
        QCOMPARE(docker.at(0).command, QStringLiteral("docker"));
        const QVector<CommandSuggestion> git = model.suggest(QStringLiteral("git"), 8);
        QCOMPARE(git.size(), 1);
        QCOMPARE(git.at(0).command, QStringLiteral("git"));
    }

    void honorsTheResultLimit()
    {
        CommandCompletionModel model;
        QStringList commands;
        for (int index = 0; index < 20; ++index)
            commands.append(QStringLiteral("cmd%1").arg(index, 2, 10, QLatin1Char('0')));
        model.setBuiltInCommands(commands);

        const QVector<CommandSuggestion> suggestions = model.suggest(QStringLiteral("cmd"), 5);
        QCOMPARE(suggestions.size(), 5);
    }
    void boundsHistorySize()
    {
        CommandCompletionModel model;
        for (int index = 0; index < 1200; ++index)
            model.recordCommand(QStringLiteral("cmd%1").arg(index));
        QCOMPARE(model.historySize(), 1000);
    }

};

QTEST_MAIN(CommandCompletionTests)
#include "command_completion_test.moc"
