/**
 * @file profile_store.cpp
 * @brief Profiles as JSON files (see profile_store.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/profile_store.hpp"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>
#include <cmath>

#include "session/file_tools.hpp"

namespace {

constexpr int kSchema = 1;
constexpr int kMaxCode = 40;
constexpr int kMaxName = 100;
constexpr int kMaxNotes = 4000;
const QString kDeletedPrefix = QStringLiteral(".deleted-");

const QStringList kSexNames{ "", "female", "male", "other" };
const QStringList kSideNames{ "", "none", "left", "right", "both" };

/** A number of the form with its limits. */
struct NumberField {
    const char *key;
    const char *label;
    const char *unit;
    double low;
    double high;
    std::optional<double> Profile::*value;
};

constexpr NumberField kNumbers[] = {
    { "heightCm", "Height", "cm", 50, 250, &Profile::heightCm },
    { "weightKg", "Weight", "kg", 10, 350, &Profile::weightKg },
    { "thighCm", "Thigh length", "cm", 10, 80, &Profile::thighCm },
    { "shankCm", "Shank length", "cm", 10, 80, &Profile::shankCm },
};

QJsonObject toJson(const Profile &profile)
{
    QJsonObject json{
        { "schema", kSchema },
        { "id", profile.id },
        { "code", profile.code },
        { "name", profile.name },
        { "sex", kSexNames.at(static_cast<int>(profile.sex)) },
        { "affectedSide", kSideNames.at(static_cast<int>(profile.affectedSide)) },
        { "notes", profile.notes },
        { "createdAt", profile.createdAt.toUTC().toString(Qt::ISODateWithMs) },
    };

    if (profile.birthYear) {
        json["birthYear"] = *profile.birthYear;
    }
    for (const NumberField &field : kNumbers) {
        if (const auto &value = profile.*field.value) {
            json[QLatin1String(field.key)] = *value;
        }
    }
    return json;
}

/**
 * Turns an older file into the current form. Schema 0 is a file without a
 * version number, with the names of the first data model (birth_year ...).
 */
void migrate(QJsonObject &json, int schema)
{
    static constexpr const char *const renamed[][2] = {
        { "birth_year", "birthYear" }, { "height_cm", "heightCm" },
        { "weight_kg", "weightKg" },   { "thigh_cm", "thighCm" },
        { "shank_cm", "shankCm" },     { "affected_side", "affectedSide" },
        { "created_at", "createdAt" },
    };

    if (schema < 1) {
        for (const auto &names : renamed) {
            const QLatin1String from(names[0]);
            const QLatin1String to(names[1]);

            if (json.contains(from) && !json.contains(to)) {
                json.insert(to, json.value(from));
            }
            json.remove(from);
        }
    }
}

std::optional<double> number(const QJsonValue &value)
{
    return value.isDouble() ? std::optional(value.toDouble()) : std::nullopt;
}

template <typename Enum> Enum choice(const QStringList &names, const QJsonValue &value)
{
    return static_cast<Enum>(std::max(0, static_cast<int>(names.indexOf(value.toString()))));
}

Profile fromJson(const QJsonObject &json, const QString &id)
{
    Profile profile;

    profile.id = id;
    profile.code = json["code"].toString().trimmed();
    profile.name = json["name"].toString();
    if (const auto year = number(json["birthYear"])) {
        profile.birthYear = static_cast<int>(std::clamp(*year, 0.0, 9999.0));
    }
    profile.sex = choice<Sex>(kSexNames, json["sex"]);
    for (const NumberField &field : kNumbers) {
        profile.*field.value = number(json[QLatin1String(field.key)]);
    }
    profile.affectedSide = choice<AffectedSide>(kSideNames, json["affectedSide"]);
    profile.notes = json["notes"].toString();
    profile.createdAt = QDateTime::fromString(json["createdAt"].toString(), Qt::ISODateWithMs);
    return profile;
}

Profile cleaned(Profile profile)
{
    profile.code = profile.code.trimmed();
    profile.name = profile.name.trimmed();
    profile.notes = profile.notes.trimmed();
    return profile;
}

bool hasRecordings(const QString &folder)
{
    return !QDir(folder).entryList({ "*.csv" }, QDir::Files).isEmpty();
}

} // namespace

/* ------------------------------------------------------------------ loading */

ProfileStore::ProfileStore(const QString &root) : root_(QDir(root).absolutePath())
{
    load();
}

void ProfileStore::load()
{
    const QDir folder(root_ + "/profiles");

    profiles_.clear();
    orphans_.clear();
    problems_.clear();
    error_.clear();
    if (!QDir().mkpath(folder.path()) || !QDir().mkpath(root_ + "/unassigned")) {
        problems_ += QStringLiteral("The data folder %1 cannot be created.")
                         .arg(QDir::toNativeSeparators(root_));
        return;
    }
    for (const QFileInfo &entry : folder.entryInfoList(
             QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString name = entry.fileName();

        if (name.startsWith(kDeletedPrefix)) { // rest of an interrupted remove()
            file_tools::removeTree(entry.absoluteFilePath());
        } else if (QUuid(name).isNull()) {
            continue;
        } else if (file_tools::isLink(entry)) {
            problems_ +=
                QStringLiteral("%1 is a link to another folder and was ignored.").arg(name);
        } else {
            loadFolder(entry.absoluteFilePath(), name);
        }
    }
    sort();
}

void ProfileStore::loadFolder(const QString &folder, const QString &id)
{
    const QString path = folder + "/profile.json";
    const QString sessions = folder + "/sessions";
    QFile file(path);
    QJsonParseError parse{};

    if (!file.exists()) {
        if (hasRecordings(sessions)) {
            orphans_ += sessions;
            problems_ += QStringLiteral("The profile file of %1 is missing. Its recordings are "
                                        "listed as unassigned.").arg(id);
        }
        return;
    }
    if (!file.open(QIODevice::ReadOnly)) { // perhaps only locked: leave it alone
        orphans_ += sessions;
        problems_ += QStringLiteral("The profile file %1 cannot be read: %2")
                         .arg(QDir::toNativeSeparators(path), file.errorString());
        return;
    }
    QJsonObject json = QJsonDocument::fromJson(file.readAll(), &parse).object();
    const int schema = json["schema"].toInt(0);
    file.close();

    if (schema > kSchema) {
        orphans_ += sessions;
        problems_ += QStringLiteral("The profile %1 was saved by a newer version of the program.")
                         .arg(json["code"].toString(id));
        return;
    }
    migrate(json, schema);
    const Profile profile = fromJson(json, id);
    if (parse.error != QJsonParseError::NoError || profile.code.isEmpty()) {
        const QString backup =
            file_tools::freeName(folder,
                                 "profile.json.corrupt-"
                                     + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"),
                                 { QString() });
        const bool renamed = QFile::rename(path, folder + '/' + backup);

        orphans_ += sessions;
        problems_ += QStringLiteral("The profile file %1 is damaged%2. Its recordings are "
                                    "listed as unassigned.")
                         .arg(QDir::toNativeSeparators(path),
                              renamed ? QStringLiteral(" and was renamed to %1").arg(backup)
                                      : QString());
        return;
    }
    profiles_.push_back(profile);
}

void ProfileStore::sort()
{
    std::sort(profiles_.begin(), profiles_.end(), [](const Profile &a, const Profile &b) {
        const int order = a.code.compare(b.code, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.id < b.id;
    });
}

/* --------------------------------------------------------------- validation */

std::vector<FieldError> ProfileStore::validate(const Profile &input) const
{
    const Profile profile = cleaned(input);
    const int thisYear = QDate::currentDate().year();
    std::vector<FieldError> errors;
    const auto isControl = [](QChar c) { return c.category() == QChar::Other_Control; };

    if (profile.code.isEmpty()) {
        errors.push_back({ "code", "Enter a code, for example SUBJ_01." });
    } else if (profile.code.size() > kMaxCode) {
        errors.push_back({ "code", QStringLiteral("The code can have at most %1 characters.")
                                       .arg(kMaxCode) });
    } else if (std::any_of(profile.code.begin(), profile.code.end(), isControl)
               || file_tools::fileLabel(profile.code) != profile.code.simplified()
               || profile.code.endsWith('.')) {
        errors.push_back({ "code", "The code cannot contain < > : \" / \\ | ? * or end with a "
                                   "full stop, because it is part of the file names." });
    } else if (std::any_of(profiles_.begin(), profiles_.end(), [&](const Profile &other) {
                   return other.id != profile.id
                          && other.code.compare(profile.code, Qt::CaseInsensitive) == 0;
               })) {
        errors.push_back({ "code", "Another profile already has this code." });
    }
    if (profile.name.size() > kMaxName) {
        errors.push_back({ "name", QStringLiteral("The name can have at most %1 characters.")
                                       .arg(kMaxName) });
    }
    if (profile.birthYear && (*profile.birthYear < 1900 || *profile.birthYear > thisYear)) {
        errors.push_back(
            { "birthYear",
              QStringLiteral("The birth year must be between 1900 and %1.").arg(thisYear) });
    }
    for (const NumberField &field : kNumbers) {
        const auto &value = profile.*field.value;

        if (value && !(*value >= field.low && *value <= field.high)) { // also refuses NaN
            errors.push_back({ field.key, QStringLiteral("%1 must be between %2 and %3 %4.")
                                              .arg(QLatin1String(field.label))
                                              .arg(field.low)
                                              .arg(field.high)
                                              .arg(QLatin1String(field.unit)) });
        }
    }
    if (profile.notes.size() > kMaxNotes) {
        errors.push_back({ "notes", QStringLiteral("The notes can have at most %1 characters.")
                                        .arg(kMaxNotes) });
    }
    return errors;
}

/* ------------------------------------------------------------------ changes */

bool ProfileStore::fail(const QString &message)
{
    error_ = message;
    return false;
}

const Profile *ProfileStore::find(const QString &id) const
{
    const auto found = std::find_if(profiles_.begin(), profiles_.end(),
                                    [&](const Profile &profile) { return profile.id == id; });

    return found == profiles_.end() ? nullptr : &*found;
}

/** Only called with the id of a loaded profile, never with text from outside. */
QString ProfileStore::folderOf(const QString &id) const
{
    return root_ + "/profiles/" + id;
}

bool ProfileStore::save(const Profile &profile)
{
    QSaveFile file(folderOf(profile.id) + "/profile.json");
    const QByteArray text = QJsonDocument(toJson(profile)).toJson();

    if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size() || !file.commit()) {
        return fail(QStringLiteral("The profile cannot be saved: %1").arg(file.errorString()));
    }
    return true;
}

std::optional<Profile> ProfileStore::create(Profile profile)
{
    profile = cleaned(std::move(profile));
    profile.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    profile.createdAt = QDateTime::currentDateTimeUtc();
    if (const auto errors = validate(profile); !errors.empty()) {
        fail(errors.front().message);
        return std::nullopt;
    }
    const QString folder = folderOf(profile.id);
    if (!QDir().mkpath(folder + "/sessions")) {
        fail(QStringLiteral("The folder %1 cannot be created.")
                 .arg(QDir::toNativeSeparators(folder)));
        return std::nullopt;
    }
    if (!save(profile)) {
        file_tools::removeTree(folder);
        return std::nullopt;
    }
    profiles_.push_back(profile);
    sort();
    return profile;
}

bool ProfileStore::update(Profile profile)
{
    const auto stored = std::find_if(profiles_.begin(), profiles_.end(), [&](const Profile &other) {
        return other.id == profile.id;
    });

    if (stored == profiles_.end()) {
        return fail("This profile no longer exists.");
    }
    profile = cleaned(std::move(profile));
    profile.createdAt = stored->createdAt;
    if (const auto errors = validate(profile); !errors.empty()) {
        return fail(errors.front().message);
    }
    if (!save(profile)) {
        return false;
    }
    *stored = std::move(profile);
    sort();
    return true;
}

QStringList ProfileStore::filesOf(const QString &id) const
{
    return find(id) != nullptr ? file_tools::filesBelow(folderOf(id)) : QStringList();
}

bool ProfileStore::remove(const QString &id)
{
    const QString folder = folderOf(id);
    const QString doomed = root_ + "/profiles/" + kDeletedPrefix + id;

    if (find(id) == nullptr) {
        return fail("This profile no longer exists.");
    }
    if (file_tools::isLink(QFileInfo(folder))) {
        return fail("The folder of this profile is a link and was not deleted.");
    }
    // Windows refuses to rename the folder while a file in it is open. So
    // either everything can be deleted or nothing has happened yet.
    if (!QDir().rename(folder, doomed)) {
        return fail("The profile cannot be deleted because one of its files is in use.");
    }
    profiles_.erase(std::find_if(profiles_.begin(), profiles_.end(),
                                 [&](const Profile &profile) { return profile.id == id; }));
    if (!file_tools::removeTree(doomed)) {
        return fail(QStringLiteral("Some files could not be deleted. They are in %1 and will be "
                                   "deleted at the next start.")
                        .arg(QDir::toNativeSeparators(doomed)));
    }
    return true;
}

QString ProfileStore::exportTo(const QString &id, const QString &folder)
{
    const Profile *profile = find(id);

    if (profile == nullptr) {
        fail("This profile no longer exists.");
        return {};
    }
    // Looks before it creates anything: the nearest folder that exists already.
    QString existing = QDir(folder).absolutePath();
    while (!QFileInfo::exists(existing) && QFileInfo(existing).path() != existing) {
        existing = QFileInfo(existing).path();
    }
    if (file_tools::isInside(existing, root_)) {
        fail("Choose a folder outside the data folder of the program.");
        return {};
    }
    if (!QDir().mkpath(folder)) {
        fail(QStringLiteral("The folder %1 cannot be created.")
                 .arg(QDir::toNativeSeparators(folder)));
        return {};
    }
    const QString target =
        folder + '/' + file_tools::freeName(folder, "profile_" + profile->code, { QString() });
    if (!file_tools::copyTree(folderOf(id), target, &error_)) {
        file_tools::removeTree(target);
        return {};
    }
    return target;
}

QString ProfileStore::sessionsFolder(const QString &id)
{
    if (!id.isEmpty() && find(id) == nullptr) {
        fail("This profile no longer exists.");
        return {};
    }
    const QString folder = id.isEmpty() ? root_ + "/unassigned" : folderOf(id) + "/sessions";
    if (!QDir().mkpath(folder) || !file_tools::isInside(folder, root_)) {
        fail(QStringLiteral("The folder %1 cannot be used for recordings.")
                 .arg(QDir::toNativeSeparators(folder)));
        return {};
    }
    return folder;
}

QStringList ProfileStore::unassignedFolders() const
{
    return QStringList(root_ + "/unassigned") + orphans_;
}
