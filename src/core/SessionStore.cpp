#include "core/SessionStore.h"

#include "core/AppPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <utility>

namespace nyan {

SessionStore::SessionStore(QString path)
    : m_path(path.isEmpty() ? AppPaths::sessionsFile() : std::move(path))
{
}

bool SessionStore::load(QString *error)
{
    m_profiles.clear();
    m_indices.clear();
    bumpRevision();
    QFile file(m_path);
    if (!file.exists())
        return true;
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法读取会话文件：%1").arg(file.errorString());
        return false;
    }

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("会话文件格式无效：%1").arg(parseError.errorString());
        return false;
    }
    if (!document.isObject()) {
        if (error)
            *error = QStringLiteral("会话文件格式无效");
        return false;
    }

    const QJsonArray sessions = document.object().value(QStringLiteral("sessions")).toArray();
    m_profiles.reserve(sessions.size());
    for (const QJsonValue &value : sessions) {
        if (!value.isObject())
            continue;
        SessionProfile profile = SessionProfile::fromJson(value.toObject());
        if (profile.host.isEmpty() && profile.name.isEmpty())
            continue;
        m_profiles.append(profile);
    }
    rebuildIndex();
    return true;
}

bool SessionStore::save(QString *error) const
{
    return writeSnapshot(m_path, m_profiles, error);
}

bool SessionStore::writeSnapshot(const QString &path, const QVector<SessionProfile> &profiles,
                                 QString *error)
{
    const QDir parent = QFileInfo(path).absoluteDir();
    if (!parent.exists() && !parent.mkpath(QStringLiteral("."))) {
        if (error)
            *error = QStringLiteral("无法创建应用数据目录：%1").arg(parent.absolutePath());
        return false;
    }

    QJsonArray sessions;
    for (const SessionProfile &profile : profiles)
        sessions.append(profile.toJson());

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("sessions"), sessions);
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法写入会话文件：%1").arg(file.errorString());
        return false;
    }
    if (file.write(payload) != payload.size()) {
        if (error)
            *error = QStringLiteral("无法写入会话文件：%1").arg(file.errorString());
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (error)
            *error = QStringLiteral("无法保存会话文件：%1").arg(file.errorString());
        return false;
    }
    return true;
}

void SessionStore::setProfiles(const QVector<SessionProfile> &profiles)
{
    m_profiles = profiles;
    rebuildIndex();
    bumpRevision();
}

void SessionStore::bumpRevision()
{
    ++m_revision;
    if (m_revision == 0)
        ++m_revision;
}

void SessionStore::rebuildIndex()
{
    m_indices.clear();
    m_indices.reserve(m_profiles.size());
    for (int index = 0; index < m_profiles.size(); ++index)
        m_indices.insert(m_profiles.at(index).id, index);
}

SessionProfile *SessionStore::find(const QString &id)
{
    const int index = indexOf(id);
    return index >= 0 ? &m_profiles[index] : nullptr;
}

const SessionProfile *SessionStore::find(const QString &id) const
{
    const int index = indexOf(id);
    return index >= 0 ? &m_profiles.at(index) : nullptr;
}

int SessionStore::indexOf(const QString &id) const
{
    return m_indices.value(id, -1);
}

void SessionStore::upsert(const SessionProfile &profile)
{
    const int index = indexOf(profile.id);
    if (index >= 0) {
        m_profiles[index] = profile;
        bumpRevision();
        return;
    }
    m_profiles.append(profile);
    m_indices.insert(profile.id, m_profiles.size() - 1);
    bumpRevision();
}

bool SessionStore::remove(const QString &id)
{
    const int index = indexOf(id);
    if (index < 0)
        return false;
    m_profiles.removeAt(index);
    rebuildIndex();
    bumpRevision();
    return true;
}

void SessionStore::touch(const QString &id)
{
    SessionProfile *profile = find(id);
    if (!profile)
        return;
    profile->lastUsedAt = QDateTime::currentDateTimeUtc();
    bumpRevision();
}

QVector<SessionProfile> SessionStore::recent(int limit) const
{
    const auto newer = [](const SessionProfile &a, const SessionProfile &b) {
        const QDateTime at = a.lastUsedAt.isValid() ? a.lastUsedAt : a.createdAt;
        const QDateTime bt = b.lastUsedAt.isValid() ? b.lastUsedAt : b.createdAt;
        if (at == bt) {
            const int byName = QString::compare(a.name, b.name, Qt::CaseInsensitive);
            if (byName != 0)
                return byName < 0;
            return QString::compare(a.id, b.id, Qt::CaseInsensitive) < 0;
        }
        return at > bt;
    };

    if (limit <= 0) {
        QVector<SessionProfile> copy = m_profiles;
        std::sort(copy.begin(), copy.end(), newer);
        return copy;
    }

    const int count = qMin(limit, m_profiles.size());
    if (count == 0)
        return {};
    if (count == m_profiles.size()) {
        QVector<SessionProfile> copy = m_profiles;
        std::sort(copy.begin(), copy.end(), newer);
        return copy;
    }

    QVector<SessionProfile> result(count);
    std::partial_sort_copy(m_profiles.cbegin(), m_profiles.cend(), result.begin(), result.end(),
                           newer);
    return result;
}

} // namespace nyan
