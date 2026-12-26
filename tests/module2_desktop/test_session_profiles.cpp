/**
 * @file test_session_profiles.cpp
 * @brief session/profile_store.hpp: saving, checking, damaged files, deletion.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/profile_store.hpp"

#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <limits>

#include "session/file_tools.hpp"
#include "kg_test.h"

namespace {

void write(const QString &path, const QByteArray &text)
{
    QFile file(path);

    QDir().mkpath(QFileInfo(path).path());
    CHECK(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
}

QByteArray read(const QString &path)
{
    QFile file(path);

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/** A folder with a "ğ" and a space, different for every test. */
QString newRoot(const QTemporaryDir &folder)
{
    static int number = 0;

    return folder.filePath(QString::fromUtf8("Doğan veri %1").arg(++number));
}

Profile person(const QString &code)
{
    Profile profile;

    profile.code = code;
    return profile;
}

bool hasError(const std::vector<FieldError> &errors, const char *field)
{
    return errors.size() == 1 && errors[0].field == field && !errors[0].message.isEmpty();
}

void testRoundTrip(const QString &root)
{
    ProfileStore store(root);
    Profile full = person("  SUBJ_01 ");

    CHECK(store.profiles().empty() && store.problems().isEmpty());
    CHECK(QFileInfo(root + "/unassigned").isDir());
    full.name = QString::fromUtf8("Çağrı Işık");
    full.birthYear = 1990;
    full.sex = Sex::Female;
    full.heightCm = 171.5;
    full.weightKg = 64.25;
    full.thighCm = 43;
    full.shankCm = 41.5;
    full.affectedSide = AffectedSide::Right;
    full.notes = "line 1\nline \"2\"";
    const auto created = store.create(full);
    CHECK(created && created->code == "SUBJ_01" && created->id.size() == 36);
    CHECK(store.create(person("ANON")).has_value());

    ProfileStore again(root);
    CHECK(again.problems().isEmpty());
    if (!CHECK(again.profiles().size() == 2) || !CHECK(again.find(created->id) != nullptr)) {
        return;
    }
    CHECK(again.profiles()[0].code == "ANON" && !again.profiles()[0].heightCm);
    const Profile &loaded = *again.find(created->id);
    CHECK(loaded.name == full.name && loaded.notes == full.notes);
    CHECK(loaded.birthYear == 1990 && loaded.heightCm == 171.5 && loaded.weightKg == 64.25);
    CHECK(loaded.thighCm == 43.0 && loaded.shankCm == 41.5);
    CHECK(loaded.sex == Sex::Female && loaded.affectedSide == AffectedSide::Right);
    CHECK(loaded.createdAt.isValid() && loaded.createdAt == created->createdAt);

    Profile changed = loaded;
    changed.code = "SUBJ_02";
    changed.weightKg.reset();
    changed.createdAt = QDateTime();
    CHECK(again.update(changed));
    store.load();
    CHECK(store.find(created->id)->code == "SUBJ_02" && !store.find(created->id)->weightKg);
    CHECK(store.find(created->id)->createdAt == created->createdAt);
    changed.id = "no such id";
    CHECK(!store.update(changed) && !store.lastError().isEmpty());
}

void testValidation(const QString &root)
{
    ProfileStore store(root);
    const auto stored = store.create(person("A1"));
    Profile p = person("B1");

    CHECK(stored && store.validate(*stored).empty()); // its own code is not a duplicate
    CHECK(store.validate(p).empty());
    CHECK(hasError(store.validate(person("  ")), "code"));
    CHECK(hasError(store.validate(person("a1 ")), "code"));
    CHECK(hasError(store.validate(person("A/B")), "code"));
    CHECK(hasError(store.validate(person("A.")), "code"));
    CHECK(hasError(store.validate(person("A\nB")), "code"));
    CHECK(hasError(store.validate(person(QString(41, 'x'))), "code"));
    CHECK(store.validate(person(QString::fromUtf8("Şule 1"))).empty());
    p.name = QString(101, 'x');
    CHECK(hasError(store.validate(p), "name"));
    p.name.clear();
    p.birthYear = 1899;
    CHECK(hasError(store.validate(p), "birthYear"));
    p.birthYear = QDate::currentDate().year() + 1;
    CHECK(hasError(store.validate(p), "birthYear"));
    p.birthYear.reset();
    p.heightCm = 1.75; // metres
    CHECK(hasError(store.validate(p), "heightCm"));
    p.heightCm = std::numeric_limits<double>::quiet_NaN();
    CHECK(hasError(store.validate(p), "heightCm"));
    p.heightCm = 250;
    p.weightKg = 5;
    CHECK(hasError(store.validate(p), "weightKg"));
    p.weightKg = 70;
    p.thighCm = 100;
    CHECK(hasError(store.validate(p), "thighCm"));
    p.shankCm = 1;
    CHECK(store.validate(p).size() == 2);
    CHECK(!store.create(p) && !store.lastError().isEmpty());
    CHECK(!store.create(person("a1")));
    CHECK(store.profiles().size() == 1);
    CHECK(QDir(root + "/profiles").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 1);
}

void testOldSchemaAndDamage(const QString &root)
{
    const QString profiles = root + "/profiles/";
    const QString old = "11111111-1111-1111-1111-111111111111";
    const QString cut = "22222222-2222-2222-2222-222222222222";
    const QString newer = "33333333-3333-3333-3333-333333333333";
    const QString lost = "44444444-4444-4444-4444-444444444444";
    const QByteArray future = R"({"schema": 99, "code": "NEW"})";

    write(profiles + old + "/profile.json",
          R"({"id": "x", "code": "OLD", "birth_year": 1980, "height_cm": 180.5,
              "affected_side": "left", "created_at": "2025-01-02T03:04:05.000Z"})");
    write(profiles + cut + "/profile.json", R"({"schema": 1, "code": "CU)");
    write(profiles + cut + "/sessions/session_20260101_101010_CUT_SQUAT.csv", "data");
    write(profiles + newer + "/profile.json", future);
    write(profiles + lost + "/sessions/a.csv", "data");
    write(profiles + "notes.txt", "not a profile");
    write(profiles + "holiday/profile.json", "{}");

    ProfileStore store(root);
    if (CHECK(store.profiles().size() == 1)) {
        const Profile &p = store.profiles()[0];
        CHECK(p.id == old && p.code == "OLD" && p.birthYear == 1980 && p.heightCm == 180.5);
        CHECK(p.affectedSide == AffectedSide::Left && p.createdAt.date().year() == 2025);
        CHECK(store.update(p));
        const QJsonObject json =
            QJsonDocument::fromJson(read(profiles + old + "/profile.json")).object();
        CHECK(json["schema"].toInt() == 1 && json["birthYear"].toInt() == 1980);
        CHECK(!json.contains("birth_year"));
    }
    CHECK(store.problems().size() == 3);
    const QStringList kept = QDir(profiles + cut).entryList({ "profile.json*" }, QDir::Files);
    CHECK(kept.size() == 1 && kept[0].startsWith("profile.json.corrupt-"));
    CHECK(read(profiles + cut + '/' + kept.value(0)) == R"({"schema": 1, "code": "CU)");
    CHECK(read(profiles + newer + "/profile.json") == future); // left alone
    CHECK(store.unassignedFolders().contains(profiles + cut + "/sessions"));
    CHECK(store.unassignedFolders().contains(profiles + lost + "/sessions"));
    CHECK(store.unassignedFolders().first() == root + "/unassigned");
    CHECK(store.create(person("CUT")).has_value());
}

void testDeletion(const QString &root)
{
    ProfileStore store(root);
    const auto doomed = store.create(person("GO"));
    const auto kept = store.create(person("STAY"));

    write(root + "/outside/treasure.txt", "precious");
    write(store.sessionsFolder(kept->id) + "/a.csv", "a");
    write(store.sessionsFolder(QString()) + "/b.csv", "b");
    write(store.sessionsFolder(doomed->id) + "/c.csv", "c");
    write(store.sessionsFolder(doomed->id) + "/c.json", "{}");
    CHECK(store.filesOf(doomed->id).size() == 3);
    CHECK(store.filesOf("..").isEmpty());

    CHECK(!store.remove("..") && !store.remove("") && !store.remove("../outside"));
    CHECK(read(root + "/outside/treasure.txt") == "precious");

#ifdef Q_OS_WIN
    // A junction inside the folder must not lead the deletion out of it.
    const QString link = store.sessionsFolder(doomed->id) + "/link";
    QProcess::execute("cmd", { "/c", "mklink", "/J", QDir::toNativeSeparators(link),
                               QDir::toNativeSeparators(root + "/outside") });
    CHECK(file_tools::isLink(QFileInfo(link)));
    CHECK(store.filesOf(doomed->id).size() == 4);
    {
        QFile open(store.sessionsFolder(doomed->id) + "/c.csv");
        CHECK(open.open(QIODevice::ReadOnly));
        CHECK(!store.remove(doomed->id) && !store.lastError().isEmpty());
        CHECK(store.filesOf(doomed->id).size() == 4 && store.find(doomed->id) != nullptr);
    }
#else
    CHECK(QFile::link(root + "/outside", store.sessionsFolder(doomed->id) + "/link"));
#endif
    CHECK(store.remove(doomed->id));
    CHECK(!QFileInfo::exists(root + "/profiles/" + doomed->id));
    CHECK(QDir(root + "/profiles")
              .entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)
          == QStringList(kept->id));
    CHECK(read(root + "/outside/treasure.txt") == "precious");
    CHECK(read(store.sessionsFolder(kept->id) + "/a.csv") == "a");
    CHECK(read(root + "/unassigned/b.csv") == "b");
    CHECK(!store.remove(doomed->id));
    CHECK(store.sessionsFolder(doomed->id).isEmpty());

    // A deletion that was interrupted is finished at the next start.
    write(root + "/profiles/.deleted-" + doomed->id + "/profile.json", "{}");
    store.load();
    CHECK(!QFileInfo::exists(root + "/profiles/.deleted-" + doomed->id));
}

/** A profile or session folder that is itself a link is not used. */
void testLinkedFolders(const QString &root)
{
#ifdef Q_OS_WIN
    const QString id = "55555555-5555-5555-5555-555555555555";
    const auto junction = [](const QString &link, const QString &target) {
        QProcess::execute("cmd", { "/c", "mklink", "/J", QDir::toNativeSeparators(link),
                                   QDir::toNativeSeparators(target) });
    };

    write(root + " elsewhere/profile.json", R"({"schema": 1, "code": "LINK"})");
    QDir().mkpath(root + "/profiles");
    junction(root + "/profiles/" + id, root + " elsewhere");
    ProfileStore store(root);
    CHECK(store.profiles().empty() && store.problems().size() == 1);
    const auto p = store.create(person("P"));
    CHECK(QDir().rmdir(root + "/profiles/" + p->id + "/sessions"));
    junction(root + "/profiles/" + p->id + "/sessions", root + " elsewhere");
    CHECK(store.sessionsFolder(p->id).isEmpty() && !store.lastError().isEmpty());
    // Exporting through a link back into the data folder would never end.
    junction(root + " back", root + "/profiles/" + p->id);
    CHECK(store.exportTo(p->id, root + " back").isEmpty());
#else
    (void)root;
#endif
}

void testExport(const QString &root)
{
    ProfileStore store(root);
    const auto p = store.create(person(QString::fromUtf8("Ağrı 1")));
    const QString target = root + " backup";

    write(store.sessionsFolder(p->id) + "/a.csv", "a");
    const QString first = store.exportTo(p->id, target);
    CHECK(first == target + QString::fromUtf8("/profile_Ağrı 1"));
    CHECK(read(first + "/sessions/a.csv") == "a");
    CHECK(read(first + "/profile.json") == read(root + "/profiles/" + p->id + "/profile.json"));
    CHECK(store.exportTo(p->id, target) == first + " (2)");
    CHECK(store.exportTo(p->id, store.sessionsFolder(p->id)).isEmpty());
    CHECK(!store.lastError().isEmpty());
    CHECK(store.exportTo(p->id, root + "/new/deeper").isEmpty());
    CHECK(!QFileInfo::exists(root + "/new")); // refused, and nothing was left behind
    CHECK(store.exportTo("unknown", target).isEmpty());
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QTemporaryDir folder;

    CHECK(folder.isValid());
    testRoundTrip(newRoot(folder));
    testValidation(newRoot(folder));
    testOldSchemaAndDamage(newRoot(folder));
    testDeletion(newRoot(folder));
    testLinkedFolders(newRoot(folder));
    testExport(newRoot(folder));
    return kg_test_result("session_profiles");
}
