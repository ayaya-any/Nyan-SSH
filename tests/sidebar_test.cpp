#include "ui/Sidebar.h"

#include <QApplication>
#include <QLayout>
#include <QWidget>
#include <QtTest>

using namespace nyan;
using namespace nyan::ui;

namespace {

SessionProfile profile(const QString &id, const QString &name, const QDateTime &lastUsed = {})
{
    SessionProfile value;
    value.id = id;
    value.name = name;
    value.host = QStringLiteral("127.0.0.1");
    value.username = QStringLiteral("nyan");
    value.createdAt = QDateTime::fromSecsSinceEpoch(1000);
    value.lastUsedAt = lastUsed;
    return value;
}

QVector<QWidget *> cardsInOrder(Sidebar *sidebar)
{
    QVector<QWidget *> cards;
    auto *container = sidebar->findChild<QWidget *>(QStringLiteral("sessionListContainer"));
    if (!container || !container->layout())
        return cards;
    QLayout *layout = container->layout();
    for (int index = 0; index < layout->count(); ++index) {
        QWidget *widget = layout->itemAt(index) ? layout->itemAt(index)->widget() : nullptr;
        if (widget && widget->property("sessionId").isValid())
            cards.append(widget);
    }
    return cards;
}

QSet<QWidget *> cardSet(const QVector<QWidget *> &cards)
{
    return QSet<QWidget *>(cards.cbegin(), cards.cend());
}

} // namespace

class SidebarTests : public QObject {
    Q_OBJECT
private slots:
    void reusesCardsForIdenticalProfiles()
    {
        Sidebar sidebar;
        const QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha")),
            profile(QStringLiteral("b"), QStringLiteral("Beta")),
            profile(QStringLiteral("c"), QStringLiteral("Gamma")),
        };
        sidebar.setProfiles(profiles);
        const QVector<QWidget *> first = cardsInOrder(&sidebar);
        QCOMPARE(first.size(), 3);

        sidebar.setProfiles(profiles);
        QVERIFY(first == cardsInOrder(&sidebar));
    }

    void recreatesOnlyChangedCard()
    {
        Sidebar sidebar;
        QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha")),
            profile(QStringLiteral("b"), QStringLiteral("Beta")),
            profile(QStringLiteral("c"), QStringLiteral("Gamma")),
        };
        sidebar.setProfiles(profiles);
        const QVector<QWidget *> first = cardsInOrder(&sidebar);
        QCOMPARE(first.size(), 3);

        profiles[0].name = QStringLiteral("Alpha renamed");
        sidebar.setProfiles(profiles);
        const QVector<QWidget *> second = cardsInOrder(&sidebar);

        QCOMPARE(second.size(), 3);
        QVERIFY(second.at(0) != first.at(0));
        QCOMPARE(second.at(1), first.at(1));
        QCOMPARE(second.at(2), first.at(2));
    }

    void reordersWithoutRecreatingCards()
    {
        Sidebar sidebar;
        QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha")),
            profile(QStringLiteral("b"), QStringLiteral("Beta")),
            profile(QStringLiteral("c"), QStringLiteral("Gamma")),
        };
        sidebar.setProfiles(profiles);
        const QVector<QWidget *> first = cardsInOrder(&sidebar);
        QCOMPARE(first.size(), 3);

        profiles[2].lastUsedAt = QDateTime::fromSecsSinceEpoch(2000);
        sidebar.setProfiles(profiles);
        const QVector<QWidget *> second = cardsInOrder(&sidebar);

        QCOMPARE(cardSet(first), cardSet(second));
        QCOMPARE(second.at(0)->property("sessionId").toString(), QStringLiteral("c"));
    }
};

int main(int argc, char **argv)
{
    Q_INIT_RESOURCE(resources);
    QApplication app(argc, argv);
    SidebarTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "sidebar_test.moc"
