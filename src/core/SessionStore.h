#pragma once

#include "core/SessionProfile.h"

#include <QHash>
#include <QString>
#include <QVector>

namespace nyan {

class SessionStore {
public:
    explicit SessionStore(QString path = {});

    bool load(QString *error = nullptr);
    bool save(QString *error = nullptr) const;
    static bool writeSnapshot(const QString &path, const QVector<SessionProfile> &profiles,
                              QString *error = nullptr);

    const QVector<SessionProfile> &profiles() const { return m_profiles; }
    void setProfiles(const QVector<SessionProfile> &profiles);

    /// Mutating through find() bypasses revision tracking; use upsert() instead.
    SessionProfile *find(const QString &id);
    const SessionProfile *find(const QString &id) const;
    int indexOf(const QString &id) const;

    void upsert(const SessionProfile &profile);
    bool remove(const QString &id);

    void touch(const QString &id);
    QVector<SessionProfile> recent(int limit) const;

    QString path() const { return m_path; }
    quint64 revision() const { return m_revision; }

private:
    void rebuildIndex();
    void bumpRevision();

    QString m_path;
    QVector<SessionProfile> m_profiles;
    QHash<QString, int> m_indices;
    quint64 m_revision = 0;
};

} // namespace nyan
