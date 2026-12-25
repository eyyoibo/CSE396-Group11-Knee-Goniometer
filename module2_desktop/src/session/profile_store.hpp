/**
 * @file profile_store.hpp
 * @brief The measured persons and their folders on this computer.
 *
 *   <root>/profiles/<uuid>/profile.json      one person
 *   <root>/profiles/<uuid>/sessions/         the recordings of that person
 *   <root>/unassigned/                       recordings without a person
 *
 * Nothing leaves the computer, and links are never followed out of the root.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_SESSION_PROFILE_STORE_HPP
#define KG_DESKTOP_SESSION_PROFILE_STORE_HPP

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

enum class Sex { Unspecified, Female, Male, Other };
enum class AffectedSide { Unspecified, None, Left, Right, Both };

struct Profile {
    QString id;   /**< UUID, given by ProfileStore::create() */
    QString code; /**< Required and unique; goes into the file names */
    QString name; /**< May stay empty for an anonymous person */
    std::optional<int> birthYear;
    Sex sex = Sex::Unspecified;
    std::optional<double> heightCm;
    std::optional<double> weightKg;
    std::optional<double> thighCm; /**< Hip to knee   */
    std::optional<double> shankCm; /**< Knee to ankle */
    AffectedSide affectedSide = AffectedSide::Unspecified;
    QString notes;
    QDateTime createdAt; /**< UTC, given by ProfileStore::create() */
};

/** One field of the form that has to be corrected. */
struct FieldError {
    QString field;   /**< Name of the member of Profile, e.g. "heightCm" */
    QString message; /**< For the user */
};

class ProfileStore {
public:
    /** Creates the folders if needed and loads the profiles. */
    explicit ProfileStore(const QString &root);

    /** Reads everything again. */
    void load();

    QString root() const { return root_; }

    /** Sorted by code. */
    const std::vector<Profile> &profiles() const { return profiles_; }
    const Profile *find(const QString &id) const;

    /** What was wrong while loading, for the user: corrupt files, links ... */
    const QStringList &problems() const { return problems_; }

    /** Why the last call failed. */
    QString lastError() const { return error_; }

    /** All mistakes of the form; empty if the profile can be saved. */
    std::vector<FieldError> validate(const Profile &profile) const;

    /** Saves a new person and returns it with its id. */
    std::optional<Profile> create(Profile profile);
    bool update(Profile profile);

    /** All files that remove() would delete, for the question to the user. */
    QStringList filesOf(const QString &id) const;

    /** Deletes the person with all recordings. Nothing is deleted if a file is in use. */
    bool remove(const QString &id);

    /** Copies the person with all recordings into a new folder inside
     *  @p folder; returns the new folder, or an empty text on an error. */
    QString exportTo(const QString &id, const QString &folder);

    /** Where to record; an empty id means no person. Empty text on an error. */
    QString sessionsFolder(const QString &id);

    /** Folders with recordings that belong to no loaded profile: "unassigned"
     *  and those of persons whose file was corrupt. */
    QStringList unassignedFolders() const;

private:
    void loadFolder(const QString &folder, const QString &id);
    bool save(const Profile &profile);
    bool fail(const QString &message);
    void sort();
    QString folderOf(const QString &id) const;

    QString root_;
    std::vector<Profile> profiles_;
    QStringList orphans_; /**< Session folders without a readable profile */
    QStringList problems_;
    QString error_;
};

#endif // KG_DESKTOP_SESSION_PROFILE_STORE_HPP
