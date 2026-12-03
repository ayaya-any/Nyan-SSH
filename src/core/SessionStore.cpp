#include "core/SessionStore.h"

#include "core/AppPaths.h"

#include <QFile>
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
    if (!AppPaths::ensureDataDir(error))
        return false;

    QJsonArray sessions;
    for (const SessionProfile &profile : m_profiles)
        sessions.append(profile.toJson());

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("sessions"), sessions);

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法写入会话文件：%1").arg(file.errorString());
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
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
        return;
    }
    m_profiles.append(profile);
    m_indices.insert(profile.id, m_profiles.size() - 1);
}

bool SessionStore::remove(const QString &id)
{
    const int index = indexOf(id);
    if (index < 0)
        return false;
    m_profiles.removeAt(index);
    rebuildIndex();
    return true;
}

void SessionStore::touch(const QString &id)
{
    SessionProfile *profile = find(id);
    if (!profile)
        return;
    profile->lastUsedAt = QDateTime::currentDateTimeUtc();
}

QVector<SessionProfile> SessionStore::recent(int limit) const
{
    QVector<SessionProfile> copy = m_profiles;
    const auto newer = [](const SessionProfile &a, const SessionProfile &b) {
        const QDateTime at = a.lastUsedAt.isValid() ? a.lastUsedAt : a.createdAt;
        const QDateTime bt = b.lastUsedAt.isValid() ? b.lastUsedAt : b.createdAt;
        if (at == bt)
            return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
        return at > bt;
    };
    const int count = limit > 0 ? qMin(limit, copy.size()) : copy.size();
    if (count < copy.size()) {
        std::partial_sort(copy.begin(), copy.begin() + count, copy.end(), newer);
        copy.resize(count);
    } else {
        std::sort(copy.begin(), copy.end(), newer);
    }
    return copy;
}

} // namespace nyan
