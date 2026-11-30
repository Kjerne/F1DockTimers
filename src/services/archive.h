#pragma once
// Finished rounds kept on this PC, one file per season (<cache>/archive/<season>.json):
// standings after each round, its race, qualifying and sprint, and the season's race list.
// Past rounds do not change, so each is fetched once; the round picker reads them from here first
// and they stay available when Jolpica is down or the season has rolled over.
//
// The file is read on each lookup (it is small and lookups are rare) so deleting it from the
// settings takes effect at once.

#include <QJsonObject>
#include <QString>
#include <optional>

namespace f1 {

class Archive {
public:
    // `dir` empty: nothing is read or written (tests that pass no cache file).
    explicit Archive(QString dir = {}) : m_dir(std::move(dir)) {}

    // kind: "drivers", "constructors", "results", "qualifying", "sprint".
    std::optional<QJsonObject> get(const QString& season, const QString& round, const QString& kind) const;
    void put(const QString& season, const QString& round, const QString& kind, const QJsonObject& data);
    std::optional<QJsonObject> races(const QString& season) const;
    void putRaces(const QString& season, const QJsonObject& data);

    QString dir() const { return m_dir; }
    static bool validSeason(const QString& s);
    static bool validRound(const QString& r);

    // Bytes the archive files take on disk, and deleting them all.
    static qint64 bytes(const QString& dir);
    static void clear(const QString& dir);

private:
    QJsonObject load(const QString& season) const;
    void save(const QString& season, const QJsonObject& file);
    QString m_dir;
};

}  // namespace f1
