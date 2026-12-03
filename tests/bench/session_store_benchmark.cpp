// Repeatable benchmark for session JSON serialization and atomic persistence.
// Usage: nyan_session_store_bench [--profiles 1000] [--iterations 5]

#include "core/SessionStore.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTextStream>
#include <QVector>

#include <algorithm>

using namespace nyan;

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
        profile.port = static_cast<quint16>(2200 + (index % 100));
        profile.username = QStringLiteral("user%1").arg(index);
        profile.privateKeyPath = QStringLiteral("C:/Users/nyan/.ssh/id_%1").arg(index);
        profile.note = QStringLiteral("Benchmark profile %1 with a short note").arg(index);
        profile.color = SessionProfile::accentPalette().at(index % SessionProfile::accentPalette().size());
        profile.auth = index % 2 == 0 ? AuthType::PublicKey : AuthType::Password;
        profile.rememberPassword = index % 3 == 0;
        profile.autoLogin = index % 4 == 0;
        profile.createdAt = QDateTime::fromSecsSinceEpoch(1600000000 + index);
        profile.lastUsedAt = QDateTime::fromSecsSinceEpoch(1700000000 + index);
        profiles.append(profile);
    }
    return profiles;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int count = 1000;
    int iterations = 5;
    const QStringList arguments = app.arguments();
    for (int index = 1; index + 1 < arguments.size(); ++index) {
        if (arguments.at(index) == QStringLiteral("--profiles"))
            count = qMax(1, arguments.at(index + 1).toInt());
        else if (arguments.at(index) == QStringLiteral("--iterations"))
            iterations = qMax(1, arguments.at(index + 1).toInt());
    }

    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;
    SessionStore store(dir.filePath(QStringLiteral("sessions.json")));
    store.setProfiles(makeProfiles(count));

    QVector<double> samples;
    samples.reserve(iterations);
    for (int iteration = 0; iteration < iterations; ++iteration) {
        QString error;
        QElapsedTimer timer;
        timer.start();
        if (!store.save(&error)) {
            out() << "save failed: " << error << "\n";
            return 1;
        }
        samples.append(timer.nsecsElapsed() / 1.0e6);
    }
    std::sort(samples.begin(), samples.end());
    const double median = samples.at(samples.size() / 2);

    QElapsedTimer recentTimer;
    recentTimer.start();
    const QVector<SessionProfile> recent = store.recent(4);
    const double recentMs = recentTimer.nsecsElapsed() / 1.0e6;

    out() << "Nyan SSH session-store benchmark | Qt " << qVersion() << "\n";
    out() << count << " profiles: median=" << QString::number(median, 'f', 2)
          << " ms, min=" << QString::number(samples.first(), 'f', 2)
          << " ms, max=" << QString::number(samples.last(), 'f', 2)
          << " ms, recent4=" << QString::number(recentMs, 'f', 3)
          << " ms (returned=" << recent.size() << ")\n";
    out().flush();
    return 0;
}
