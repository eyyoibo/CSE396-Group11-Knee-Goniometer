/**
 * @file movement_store.cpp
 * @brief See movement_store.hpp.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "movement/movement_store.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

namespace {

const QString kEnding = QStringLiteral(KG_MOVEMENT_FILE_EXTENSION);

QString tr(const char *text)
{
    return QCoreApplication::translate("MovementStore", text);
}

kg_movement_t example()
{
    kg_movement_t movement;
    kg_movement_example(&movement);
    return movement;
}

QString comparable(const QString &name)
{
    return name.normalized(QString::NormalizationForm_KC).simplified().toCaseFolded();
}

} // namespace

MovementStore::MovementStore(const QString &root)
    : folder_(QDir(root).absolutePath() + QStringLiteral("/movements"))
{
    load();
}

QString MovementStore::pathOf(const QString &id) const
{
    return folder_ + '/' + id + kEnding;
}

void MovementStore::load()
{
    movements_.assign(1, example());
    problems_.clear();
    error_.clear();
    if (!QDir().mkpath(folder_)) {
        problems_ += tr("The folder %1 cannot be created.").arg(QDir::toNativeSeparators(folder_));
        return;
    }
    const auto entries = QDir(folder_).entryInfoList({'*' + kEnding}, QDir::Files | QDir::Hidden,
                                                     QDir::Name);
    for (const QFileInfo &entry : entries) {
        const auto skip = [&](const QString &why) {
            problems_ += tr("%1 was left out: %2").arg(entry.fileName(), why);
        };
        QFile file(entry.absoluteFilePath());
        kg_movement_t movement;

        if (entry.isSymLink()) {
            skip(tr("it is a link to another file."));
            continue;
        }
        if (!file.open(QIODevice::ReadOnly)) {
            skip(tr("it cannot be read (%1).").arg(file.errorString()));
            continue;
        }
        /* one byte more than allowed is enough to see that it is too long */
        const QByteArray text = file.read(KG_MOVEMENT_FILE_CAPACITY + 1);
        if (kg_movement_read(text.constData(), size_t(text.size()), &movement) != KG_OK) {
            skip(tr("the file is damaged."));
        } else if (entry.completeBaseName() != QLatin1String(movement.id)
                   || isExample(QLatin1String(movement.id))) {
            skip(tr("the file was renamed."));
        } else {
            movements_.push_back(movement);
        }
    }
    sort();
}

void MovementStore::sort()
{
    std::stable_sort(movements_.begin() + 1, movements_.end(),
                     [](const kg_movement_t &a, const kg_movement_t &b) {
                         return QString::localeAwareCompare(QString::fromUtf8(a.name),
                                                            QString::fromUtf8(b.name)) < 0;
                     });
}

const kg_movement_t *MovementStore::find(const QString &id) const
{
    const auto found = std::find_if(movements_.begin(), movements_.end(),
                                    [&](const kg_movement_t &m) { return id == m.id; });
    return found != movements_.end() ? &*found : nullptr;
}

bool MovementStore::isExample(const QString &id)
{
    static const QString exampleId = QString::fromLatin1(example().id);
    return id == exampleId;
}

QString MovementStore::newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool MovementStore::isNameFree(const QString &name, const QString &exceptId) const
{
    return std::none_of(movements_.begin(), movements_.end(), [&](const kg_movement_t &m) {
        return exceptId != m.id && comparable(QString::fromUtf8(m.name)) == comparable(name);
    });
}

bool MovementStore::fail(const QString &message)
{
    error_ = message;
    return false;
}

bool MovementStore::save(const kg_movement_t &movement)
{
    if (!isNameFree(QString::fromUtf8(movement.name), movement.id)) {
        return fail(tr("There is already a movement with this name."));
    }
    return write(movement, pathOf(movement.id));
}

bool MovementStore::write(const kg_movement_t &movement, const QString &path)
{
    QByteArray text(KG_MOVEMENT_FILE_CAPACITY + 1, Qt::Uninitialized);
    size_t length = 0;

    if (kg_movement_write(&movement, text.data(), size_t(text.size()), &length) != KG_OK) {
        return fail(tr("This movement cannot be saved: a value is outside its limits."));
    }
    QSaveFile file(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file.open(QIODevice::WriteOnly)
        || file.write(text.constData(), qint64(length)) != qint64(length) || !file.commit()) {
        return fail(tr("The movement cannot be saved: %1").arg(file.errorString()));
    }
    error_.clear();
    return true;
}

bool MovementStore::create(const kg_movement_t &movement)
{
    if (find(QString::fromLatin1(movement.id)) != nullptr) {
        return fail(tr("This movement was already saved."));
    }
    if (!save(movement)) {
        return false;
    }
    movements_.push_back(movement);
    sort();
    return true;
}

bool MovementStore::update(const kg_movement_t &movement)
{
    const kg_movement_t *old = find(QString::fromLatin1(movement.id));

    if (old == nullptr) {
        return fail(tr("This movement does not exist any more."));
    }
    if (isExample(QString::fromLatin1(movement.id))) {
        return fail(tr("The example cannot be changed."));
    }
    kg_movement_t next = movement;
    next.version = old->version + 1;
    if (!save(next)) {
        return false;
    }
    movements_[size_t(old - movements_.data())] = next;
    sort();
    return true;
}

bool MovementStore::setText(const QString &id, const QString &name, const QString &description)
{
    const kg_movement_t *old = find(id);

    if (old == nullptr) {
        return fail(tr("This movement does not exist any more."));
    }
    kg_movement_t next = *old;
    switch (kg_movement_set_text(&next, name.toUtf8().constData(),
                                 description.toUtf8().constData())) {
    case KG_OK:
        return update(next);
    case KG_ERR_SIZE:
        return fail(name.trimmed().isEmpty() ? tr("Enter a name.") : tr("The text is too long."));
    default:
        return fail(tr("The text has characters that cannot be saved."));
    }
}

bool MovementStore::remove(const QString &id)
{
    const kg_movement_t *old = find(id);

    if (old == nullptr || isExample(id)) {
        return fail(old == nullptr ? tr("This movement does not exist any more.")
                                   : tr("The example cannot be deleted."));
    }
    QFile file(pathOf(id));
    if (file.exists() && !file.remove()) {
        return fail(tr("The file cannot be deleted: %1").arg(file.errorString()));
    }
    movements_.erase(movements_.begin() + (old - movements_.data()));
    error_.clear();
    return true;
}

QString MovementStore::importFile(const QString &path)
{
    QFile file(path);
    kg_movement_t movement;

    if (!file.open(QIODevice::ReadOnly)) {
        fail(tr("The file cannot be read: %1").arg(file.errorString()));
        return QString();
    }
    const QByteArray text = file.read(KG_MOVEMENT_FILE_CAPACITY + 1);
    if (kg_movement_read(text.constData(), size_t(text.size()), &movement) != KG_OK) {
        fail(tr("This is not a movement of this program, or the file is damaged."));
        return QString();
    }
    const QString id = QString::fromLatin1(movement.id);
    if (find(id) != nullptr) {
        fail(tr("This movement is already in the list: %1").arg(QString::fromUtf8(find(id)->name)));
        return QString();
    }
    const QString name = QString::fromUtf8(movement.name);
    const QByteArray description(movement.description);
    for (int number = 2; !isNameFree(QString::fromUtf8(movement.name)); number++) {
        const QString other = QStringLiteral("%1 (%2)").arg(name).arg(number);
        if (kg_movement_set_text(&movement, other.toUtf8().constData(), description.constData())
            != KG_OK) {
            fail(tr("There is already a movement with this name."));
            return QString();
        }
    }
    return create(movement) ? id : QString();
}

bool MovementStore::exportFile(const QString &id, const QString &path)
{
    const kg_movement_t *movement = find(id);

    return movement != nullptr ? write(*movement, path)
                               : fail(tr("This movement does not exist any more."));
}

QString MovementStore::fileName(const kg_movement_t &movement)
{
    static const QRegularExpression forbidden(QStringLiteral("[\\x{0000}-\\x{001f}\\\\/:*?\"<>|]+"));
    static const QRegularExpression dots(QStringLiteral("^\\.+|\\.+$"));
    const QString name = QString::fromUtf8(movement.name)
                             .replace(forbidden, QStringLiteral(" "))
                             .simplified()
                             .remove(dots)
                             .left(60)
                             .trimmed();
    return (name.isEmpty() ? QStringLiteral("movement") : name) + kEnding;
}
