#include "ui/Sidebar.h"
#include "ui/WelcomePage.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QCoreApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QSet>
#include <QSignalSpy>
#include <QtTest>

using namespace nyan;
using namespace nyan::ui;

namespace {

SessionProfile profile(const QString &id, const QString &name, qint64 lastUsed = 0)
{
    SessionProfile value;
    value.id = id;
    value.name = name;
    value.host = QStringLiteral("127.0.0.1");
    value.username = QStringLiteral("nyan");
    value.createdAt = QDateTime::fromSecsSinceEpoch(1000);
    if (lastUsed > 0)
        value.lastUsedAt = QDateTime::fromSecsSinceEpoch(lastUsed);
    return value;
}

QAbstractItemModel *listModel(Sidebar *sidebar)
{
    auto *view = sidebar->findChild<QListView *>(QStringLiteral("sessionListView"));
    return view ? view->model() : nullptr;
}

QStringList displayNames(QAbstractItemModel *model)
{
    QStringList names;
    if (!model)
        return names;
    for (int row = 0; row < model->rowCount(); ++row)
        names.append(model->data(model->index(row, 0), Qt::DisplayRole).toString());
    return names;
}

QStringList ids(QAbstractItemModel *model)
{
    QStringList result;
    if (!model)
        return result;
    for (int row = 0; row < model->rowCount(); ++row)
        result.append(model->data(model->index(row, 0), Qt::UserRole).toString());
    return result;
}

} // namespace

class SidebarTests : public QObject {
    Q_OBJECT
private slots:
    void sortsProfilesNewestFirst()
    {
        Sidebar sidebar;
        sidebar.setProfiles({
            profile(QStringLiteral("a"), QStringLiteral("Alpha"), 1000),
            profile(QStringLiteral("b"), QStringLiteral("Beta"), 3000),
            profile(QStringLiteral("c"), QStringLiteral("Gamma"), 2000),
        });

        QAbstractItemModel *model = listModel(&sidebar);
        QVERIFY(model);
        QCOMPARE(model->rowCount(), 3);
        QCOMPARE(displayNames(model),
                 QStringList({QStringLiteral("Beta"), QStringLiteral("Gamma"), QStringLiteral("Alpha")}));
    }

    void unchangedProfilesDoNotResetModel()
    {
        Sidebar sidebar;
        const QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha"), 3000),
            profile(QStringLiteral("b"), QStringLiteral("Beta"), 2000),
            profile(QStringLiteral("c"), QStringLiteral("Gamma"), 1000),
        };
        sidebar.setProfiles(profiles);

        QAbstractItemModel *model = listModel(&sidebar);
        QVERIFY(model);
        QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
        sidebar.setProfiles(profiles);
        QCOMPARE(resetSpy.count(), 0);
    }

    void sameRevisionSkipsModelReset()
    {
        Sidebar sidebar;
        const QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha"), 3000),
            profile(QStringLiteral("b"), QStringLiteral("Beta"), 2000),
        };
        sidebar.setProfiles(profiles, 7);
        QAbstractItemModel *model = listModel(&sidebar);
        QVERIFY(model);
        QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
        sidebar.setProfiles(profiles, 7);
        QCOMPARE(resetSpy.count(), 0);
    }

    void changedProfileUpdatesModelData()
    {
        Sidebar sidebar;
        QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha"), 3000),
            profile(QStringLiteral("b"), QStringLiteral("Beta"), 2000),
            profile(QStringLiteral("c"), QStringLiteral("Gamma"), 1000),
        };
        sidebar.setProfiles(profiles, 20);

        QAbstractItemModel *model = listModel(&sidebar);
        QVERIFY(model);
        QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
        QSignalSpy dataSpy(model, &QAbstractItemModel::dataChanged);

        profiles[1].name = QStringLiteral("Beta renamed");
        sidebar.setProfiles(profiles, 21);

        QCOMPARE(resetSpy.count(), 0);
        QVERIFY(dataSpy.count() > 0);
        QCOMPARE(model->rowCount(), 3);
        QCOMPARE(model->data(model->index(1, 0), Qt::DisplayRole).toString(),
                 QStringLiteral("Beta renamed"));
    }

    void filtersByDisplayNameHostAndUsername()
    {
        Sidebar sidebar;
        QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha"), 3000),
            profile(QStringLiteral("b"), QStringLiteral("Beta"), 2000),
            profile(QStringLiteral("c"), QStringLiteral("Gamma"), 1000),
        };
        profiles[1].host = QStringLiteral("beta.example.test");
        profiles[2].username = QStringLiteral("OpsUser");
        sidebar.setProfiles(profiles);

        QAbstractItemModel *model = listModel(&sidebar);
        auto *search = sidebar.findChild<QLineEdit *>(QStringLiteral("mTextFieldEdit"));
        QVERIFY(model);
        QVERIFY(search);

        search->setText(QStringLiteral("beta"));
        QCoreApplication::processEvents();
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 0), Qt::DisplayRole).toString(),
                 QStringLiteral("Beta"));

        search->setText(QStringLiteral("opsuser"));
        QCoreApplication::processEvents();
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 0), Qt::UserRole).toString(),
                 QStringLiteral("c"));

        search->setText(QStringLiteral("does-not-exist"));
        QCoreApplication::processEvents();
        QCOMPARE(model->rowCount(), 0);
        auto *emptyLabel = sidebar.findChild<QLabel *>(QStringLiteral("sessionEmptyLabel"));
        QVERIFY(emptyLabel);
        QCOMPARE(emptyLabel->text(), QStringLiteral("没有匹配的会话"));
    }

    void clickEmitsConnectRequested()
    {
        Sidebar sidebar;
        sidebar.resize(300, 600);
        sidebar.setProfiles({profile(QStringLiteral("a"), QStringLiteral("Alpha"), 1000)});
        sidebar.show();
        QCoreApplication::processEvents();

        auto *view = sidebar.findChild<QListView *>(QStringLiteral("sessionListView"));
        QVERIFY(view);
        QVERIFY(view->model());
        const QModelIndex index = view->model()->index(0, 0);
        QVERIFY(index.isValid());
        const QRect rect = view->visualRect(index);
        QVERIFY(rect.isValid());

        QSignalSpy spy(&sidebar, &Sidebar::connectRequested);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.takeFirst().at(0).toString(), QStringLiteral("a"));
    }

    void welcomeRecentCardsAreReused()
    {
        WelcomePage page;
        QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha"), 4000),
            profile(QStringLiteral("b"), QStringLiteral("Beta"), 3000),
            profile(QStringLiteral("c"), QStringLiteral("Gamma"), 2000),
            profile(QStringLiteral("d"), QStringLiteral("Delta"), 1000),
        };
        page.setProfiles(profiles);
        QVector<QWidget *> first = page.findChildren<QWidget *>(QStringLiteral("recentSessionCard"));
        QCOMPARE(first.size(), 4);

        profiles[0].name = QStringLiteral("Alpha renamed");
        page.setProfiles(profiles);
        QVector<QWidget *> second = page.findChildren<QWidget *>(QStringLiteral("recentSessionCard"));
        QCOMPARE(second.size(), 4);
        QCOMPARE(QSet<QWidget *>(first.cbegin(), first.cend()),
                 QSet<QWidget *>(second.cbegin(), second.cend()));
    }

    void reordersWhenLastUsedChanges()
    {
        Sidebar sidebar;
        QVector<SessionProfile> profiles = {
            profile(QStringLiteral("a"), QStringLiteral("Alpha"), 3000),
            profile(QStringLiteral("b"), QStringLiteral("Beta"), 2000),
            profile(QStringLiteral("c"), QStringLiteral("Gamma"), 1000),
        };
        sidebar.setProfiles(profiles, 30);

        QAbstractItemModel *model = listModel(&sidebar);
        QVERIFY(model);
        QCOMPARE(ids(model), QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
        QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
        QSignalSpy layoutSpy(model, &QAbstractItemModel::layoutChanged);

        profiles[2].lastUsedAt = QDateTime::fromSecsSinceEpoch(4000);
        sidebar.setProfiles(profiles, 31);

        QCOMPARE(resetSpy.count(), 0);
        QVERIFY(layoutSpy.count() > 0);
        QCOMPARE(ids(model), QStringList({QStringLiteral("c"), QStringLiteral("a"), QStringLiteral("b")}));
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
