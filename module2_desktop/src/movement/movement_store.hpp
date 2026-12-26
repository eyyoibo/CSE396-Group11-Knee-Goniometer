/**
 * @file movement_store.hpp
 * @brief The movements to copy, one .kgmove file each in <root>/movements/.
 *
 * The format and its limits are in kg/movement.h. A built-in example is always the
 * first entry; it has no file and cannot be changed.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_MOVEMENT_MOVEMENT_STORE_HPP
#define KG_DESKTOP_MOVEMENT_MOVEMENT_STORE_HPP

#include <QString>
#include <QStringList>
#include <vector>

#include "kg/movement.h"

class MovementStore {
public:
    /** Creates the folder if needed and loads the movements. */
    explicit MovementStore(const QString &root);

    /** Reads everything again. */
    void load();

    QString folder() const { return folder_; }

    /** The example, then the others by name. */
    const std::vector<kg_movement_t> &movements() const { return movements_; }
    const kg_movement_t *find(const QString &id) const;
    static bool isExample(const QString &id);

    /** Files that were skipped while loading, for the user. */
    const QStringList &problems() const { return problems_; }
    /** Why the last call failed. */
    QString lastError() const { return error_; }

    static QString newId();
    /** Names differ by more than upper and lower case. */
    bool isNameFree(const QString &name, const QString &exceptId = QString()) const;

    /** Saves a new movement; its id must be new. */
    bool create(const kg_movement_t &movement);
    /** Replaces the movement with the same id; its version becomes one higher. */
    bool update(const kg_movement_t &movement);
    bool setText(const QString &id, const QString &name, const QString &description);
    /** Deletes the file. */
    bool remove(const QString &id);

    /**
     * Adds the movement of a file from somebody else, also from the phone app.
     * If the name is taken it gets a number. Returns the id, empty = failed.
     */
    QString importFile(const QString &path);
    /** Writes a movement to a file for somebody else. */
    bool exportFile(const QString &id, const QString &path);
    /** The name of the movement without what a file name must not have. */
    static QString fileName(const kg_movement_t &movement);

private:
    QString pathOf(const QString &id) const;
    bool save(const kg_movement_t &movement);
    bool write(const kg_movement_t &movement, const QString &path);
    bool fail(const QString &message);
    void sort();

    QString folder_;
    std::vector<kg_movement_t> movements_;
    QStringList problems_;
    QString error_;
};

#endif // KG_DESKTOP_MOVEMENT_MOVEMENT_STORE_HPP
