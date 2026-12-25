/**
 * @file test_movement_store.cpp
 * @brief Tests of the files with the movements.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "kg_test.h"
#include "movement/movement_store.hpp"

namespace {

kg_movement_t movementWith(const QString &name)
{
    kg_movement_t movement;

    kg_movement_example(&movement);
    qstrncpy(movement.id, MovementStore::newId().toLatin1().constData(), sizeof(movement.id));
    CHECK(kg_movement_set_text(&movement, name.toUtf8().constData(), "Slowly.") == KG_OK);
    return movement;
}

void write(const QString &path, const QByteArray &content)
{
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly) && file.write(content) == content.size());
}

QStringList namesOf(const MovementStore &store)
{
    QStringList names;
    for (const kg_movement_t &movement : store.movements()) {
        names += QString::fromUtf8(movement.name);
    }
    return names;
}

void testLifeCycle(const QString &root)
{
    MovementStore store(root);
    const QString example = store.movements().at(0).id;
    const kg_movement_t squat = movementWith("Zorlu \u00E7\u00F6melme");
    const kg_movement_t sit = movementWith("Bench sit");

    CHECK(store.movements().size() == 1 && store.problems().isEmpty());
    CHECK(MovementStore::isExample(example) && namesOf(store).at(0).contains("Example"));
    CHECK(!store.remove(example) && !store.setText(example, "Other", ""));
    CHECK(store.create(squat));
    CHECK(store.create(sit));
    CHECK(!store.create(sit));
    CHECK(namesOf(store).mid(1) == QStringList({"Bench sit", "Zorlu \u00E7\u00F6melme"}));
    CHECK(QFile::exists(store.folder() + "/" + squat.id + ".kgmove"));

    CHECK(!store.create(movementWith("  bench  SIT ")) && !store.lastError().isEmpty());
    CHECK(!store.setText(squat.id, "Bench sit", ""));
    CHECK(!store.setText(squat.id, "  ", ""));
    CHECK(!store.setText(squat.id, QString(500, 'x'), ""));
    CHECK(!store.setText(squat.id, "a\u0007", ""));
    CHECK(store.find(squat.id)->version == 1);
    CHECK(store.setText(squat.id, "zorlu \u00C7\u00F6melme", "Two\nlines"));
    CHECK(store.find(squat.id)->version == 2);

    MovementStore again(root);
    CHECK(again.problems().isEmpty() && again.movements().size() == 3);
    CHECK(again.find(squat.id) != nullptr && again.find(squat.id)->version == 2);
    CHECK_TEXT(again.find(squat.id)->description, "Two\nlines");

    CHECK(store.remove(sit.id) && store.find(sit.id) == nullptr);
    CHECK(!store.remove(sit.id) && !store.setText(sit.id, "x", ""));
    CHECK(!QFile::exists(store.folder() + "/" + sit.id + ".kgmove"));
    CHECK(QDir(store.folder()).entryList(QDir::Files).size() == 1); // nothing temporary is left
}

/** One bad file must not hide the others. */
void testDamagedFiles(const QString &root)
{
    MovementStore store(root);
    const size_t before = store.movements().size();
    const kg_movement_t good = movementWith("Lunge");
    CHECK(store.create(good));
    const QString path = store.folder() + "/" + good.id + ".kgmove";
    QFile file(path);
    CHECK(file.open(QIODevice::ReadOnly));
    const QByteArray text = file.readAll();
    file.close();

    write(store.folder() + "/half.kgmove", text.left(text.size() / 2));
    write(store.folder() + "/empty.kgmove", {});
    write(store.folder() + "/huge.kgmove", QByteArray(3000000, 'x'));
    write(store.folder() + "/copy of it.kgmove", text);
    write(store.folder() + "/notes.txt", "not a movement");
    store.load();
    CHECK(store.movements().size() == before + 1 && store.find(good.id) != nullptr);
    CHECK(store.problems().size() == 4);

    write(path, "kgmove 1\nid ../../x\n");
    store.load();
    CHECK(store.find(good.id) == nullptr && store.problems().size() == 5);
    CHECK(QFile::exists(path)); // damaged files are never deleted
}

void testNoFolder(const QString &root)
{
    write(root + "/file", "x");
    MovementStore store(root + "/file"); // a file is where the folder should be
    CHECK(store.movements().size() == 1 && store.problems().size() == 1);
    CHECK(!store.create(movementWith("Lost")) && !store.lastError().isEmpty());
    CHECK(store.movements().size() == 1);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    const QString root = folder.path() + QStringLiteral("/a \u011F folder");

    CHECK(QDir().mkpath(root));
    testLifeCycle(root);
    testDamagedFiles(root);
    testNoFolder(root);
    return kg_test_result("test_movement_store");
}
