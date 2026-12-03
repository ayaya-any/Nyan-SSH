// Repeatable benchmark for the virtualized sidebar model and search filter.
// Usage: nyan_sidebar_bench [--profiles 1000]

#include "ui/Sidebar.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QTextStream>
#include <QVector>

using namespace nyan;
using namespace nyan::ui;

namespace {

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

QVector<SessionProfile> makeProfiles(int count)
{
    QVector<SessionProfile> profiles;
    profiles.reserve(count);
    for (int index = 0; index < count; ++index) {
        SessionProfile profile;
        profile.id = QStringLiteral("profile-%1").arg(index);
        profile.name = QStringLiteral("Profile %1").arg(index);
        profile.host = QStringLiteral("host-%1.example.com").arg(index);
        profile.username = QStringLiteral("user%1").arg(index);
        profile.lastUsedAt = QDateTime::fromSecsSinceEpoch(1700000000 + index);
        profile.createdAt = QDateTime::fromSecsSinceEpoch(1700000000 + index);
        profiles.append(profile);
    }
    return profiles;
}

void runCase(int count)
{
    Sidebar sidebar;
    QVector<SessionProfile> profiles = makeProfiles(count);
    QElapsedTimer timer;

    quint64 revision = 1;
    timer.start();
    sidebar.setProfiles(profiles, revision);
    const double firstMs = timer.nsecsElapsed() / 1.0e6;

    timer.restart();
    sidebar.setProfiles(profiles, revision);
    const double unchangedMs = timer.nsecsElapsed() / 1.0e6;

    profiles[count / 2].name += QStringLiteral(" updated");
    timer.restart();
    sidebar.setProfiles(profiles, ++revision);
    const double changedMs = timer.nsecsElapsed() / 1.0e6;

    double searchColdMs = -1.0;
    double searchWarmMs = -1.0;
    if (auto *search = sidebar.findChild<QLineEdit *>(QStringLiteral("mTextFieldEdit"))) {
        timer.restart();
        search->setText(QStringLiteral("Profile %1").arg(count / 2));
        searchColdMs = timer.nsecsElapsed() / 1.0e6;

        timer.restart();
        search->setText(QStringLiteral("Profile %1").arg(count / 3));
        searchWarmMs = timer.nsecsElapsed() / 1.0e6;
        search->clear();
    }

    out() << QStringLiteral("%1 profiles: first=%2 ms, unchanged=%3 ms, changed=%4 ms, "
                            "search-cold=%5 ms, search-warm=%6 ms\n")
                 .arg(count)
                 .arg(firstMs, 0, 'f', 2)
                 .arg(unchangedMs, 0, 'f', 2)
                 .arg(changedMs, 0, 'f', 2)
                 .arg(searchColdMs, 0, 'f', 3)
                 .arg(searchWarmMs, 0, 'f', 3);
}

} // namespace

int main(int argc, char **argv)
{
    Q_INIT_RESOURCE(resources);
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Nyan SSH sidebar benchmark"));
    int count = 1000;
    const QStringList arguments = app.arguments();
    for (int index = 1; index + 1 < arguments.size(); ++index) {
        if (arguments.at(index) == QStringLiteral("--profiles"))
            count = qMax(1, arguments.at(index + 1).toInt());
    }
    out() << "Nyan SSH sidebar benchmark | Qt " << qVersion() << "\n";
    runCase(count);
    out().flush();
    return 0;
}
