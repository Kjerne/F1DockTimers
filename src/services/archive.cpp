#include "archive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

namespace f1 {

namespace {
constexpr int ARCHIVE_VERSION = 1;
constexpr qint64 MAX_FILE_BYTES = 8 * 1024 * 1024;   // a season is ~0.5 MB; anything far bigger is not ours
const QString ROUNDS = QStringLiteral("rounds");
}  // namespace

bool Archive::validSeason(const QString& s) {
    static const QRegularExpression re(QStringLiteral("^(19[5-9]\\d|20\\d\\d)$"));
    return re.match(s).hasMatch();
}

bool Archive::validRound(const QString& r) {
    static const QRegularExpression re(QStringLiteral("^[1-9]\\d?$"));
    return re.match(r).hasMatch();
}

QJsonObject Archive::load(const QString& season) const {
    if (m_dir.isEmpty() || !validSeason(season)) return {};
    QFile f(QDir(m_dir).filePath(season + QStringLiteral(".json")));
    if (f.size() > MAX_FILE_BYTES || !f.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != ARCHIVE_VERSION) return {};
    return doc.object();
}

void Archive::save(const QString& season, const QJsonObject& file) {
    if (m_dir.isEmpty() || !validSeason(season)) return;
    QDir().mkpath(m_dir);
    QSaveFile f(QDir(m_dir).filePath(season + QStringLiteral(".json")));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(file).toJson(QJsonDocument::Compact));
    f.commit();
}

std::optional<QJsonObject> Archive::get(const QString& season, const QString& round, const QString& kind) const {
    if (!validRound(round)) return std::nullopt;
    const QJsonValue v = load(season).value(ROUNDS).toObject().value(round).toObject().value(kind);
    if (!v.isObject()) return std::nullopt;
    return v.toObject();
}

void Archive::put(const QString& season, const QString& round, const QString& kind, const QJsonObject& data) {
    if (m_dir.isEmpty() || !validSeason(season) || !validRound(round) || kind.isEmpty()) return;
    QJsonObject file = load(season);
    QJsonObject rounds = file.value(ROUNDS).toObject();
    QJsonObject one = rounds.value(round).toObject();
    QJsonObject clean = data;   // what the store adds around the parsed answer
    for (const char* k : {"loaded", "failed", "failed_at", "pick_key"}) clean.remove(QString::fromLatin1(k));
    if (one.value(kind).toObject() == clean) return;   // unchanged: no write
    one.insert(kind, clean);
    rounds.insert(round, one);
    file.insert(ROUNDS, rounds);
    file.insert(QStringLiteral("version"), ARCHIVE_VERSION);
    file.insert(QStringLiteral("season"), season);
    save(season, file);
}

std::optional<QJsonObject> Archive::races(const QString& season) const {
    const QJsonValue v = load(season).value(QStringLiteral("races"));
    if (!v.isObject()) return std::nullopt;
    return v.toObject();
}

void Archive::putRaces(const QString& season, const QJsonObject& data) {
    if (m_dir.isEmpty() || !validSeason(season)) return;
    QJsonObject file = load(season);
    QJsonObject clean = data;
    for (const char* k : {"loaded", "failed", "failed_at", "pick_key"}) clean.remove(QString::fromLatin1(k));
    if (file.value(QStringLiteral("races")).toObject() == clean) return;
    file.insert(QStringLiteral("races"), clean);
    file.insert(QStringLiteral("version"), ARCHIVE_VERSION);
    file.insert(QStringLiteral("season"), season);
    save(season, file);
}

qint64 Archive::bytes(const QString& dir) {
    qint64 total = 0;
    for (const QFileInfo& fi : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files)) total += fi.size();
    return total;
}

void Archive::clear(const QString& dir) {
    if (dir.isEmpty()) return;
    for (const QFileInfo& fi : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files))
        if (validSeason(fi.completeBaseName())) QFile::remove(fi.absoluteFilePath());
}

}  // namespace f1
