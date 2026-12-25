/**
 * @file file_tools.cpp
 * @brief Folder operations (see file_tools.hpp).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "session/file_tools.hpp"

#include <QDir>
#include <QFile>
#include <algorithm>
#include <string>

#include "kg/session_csv.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace file_tools {
namespace {

constexpr auto kEverything = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

#ifdef Q_OS_WIN
constexpr auto kPathCase = Qt::CaseInsensitive;
#else
constexpr auto kPathCase = Qt::CaseSensitive;
#endif

/** The path without any link in it; empty if it does not exist. */
QString resolved(const QString &path)
{
#ifdef Q_OS_WIN
    // QFileInfo::canonicalFilePath() does not follow junctions.
    const QString native = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    const HANDLE file = CreateFileW(reinterpret_cast<const wchar_t *>(native.utf16()), 0,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    std::wstring text(32768, L'\0');

    if (file == INVALID_HANDLE_VALUE) {
        return {};
    }
    text.resize(GetFinalPathNameByHandleW(file, text.data(), static_cast<DWORD>(text.size()), 0));
    CloseHandle(file);
    return QDir::fromNativeSeparators(QString::fromStdWString(text));
#else
    return QFileInfo(path).canonicalFilePath();
#endif
}

bool removeEntry(const QFileInfo &entry)
{
    const QString path = entry.absoluteFilePath();

    if (isLink(entry)) {
        // Windows removes a link to a folder like a folder; neither touches the target.
        return QFile::remove(path) || QDir().rmdir(path);
    }
    if (entry.isDir()) {
        return removeTree(path);
    }
    return QFile::remove(path)
           || (QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner)
               && QFile::remove(path));
}

} // namespace

bool isLink(const QFileInfo &info)
{
    return info.isSymbolicLink() || info.isJunction();
}

bool isInside(const QString &path, const QString &folder)
{
    const QString inner = resolved(path);
    const QString outer = resolved(folder);

    if (inner.isEmpty() || outer.isEmpty()) {
        return false;
    }
    return inner.compare(outer, kPathCase) == 0
           || inner.startsWith(outer.endsWith('/') ? outer : outer + '/', kPathCase);
}

QStringList filesBelow(const QString &folder)
{
    QStringList files;

    if (isLink(QFileInfo(folder))) {
        return files;
    }
    for (const QFileInfo &entry : QDir(folder).entryInfoList(kEverything, QDir::Name)) {
        if (entry.isDir() && !isLink(entry)) {
            files += filesBelow(entry.absoluteFilePath());
        } else {
            files += entry.absoluteFilePath();
        }
    }
    return files;
}

bool removeTree(const QString &folder)
{
    const QFileInfo info(folder);
    bool removed = true;

    if (isLink(info)) {
        return removeEntry(info);
    }
    for (const QFileInfo &entry : QDir(folder).entryInfoList(kEverything)) {
        removed = removeEntry(entry) && removed;
    }
    return removed && QDir().rmdir(folder);
}

bool copyTree(const QString &from, const QString &to, QString *error)
{
    if (!QDir().mkpath(to)) {
        *error = QStringLiteral("The folder %1 cannot be created.")
                     .arg(QDir::toNativeSeparators(to));
        return false;
    }
    for (const QFileInfo &entry : QDir(from).entryInfoList(kEverything, QDir::Name)) {
        const QString target = to + '/' + entry.fileName();

        if (isLink(entry)) {
            continue;
        }
        if (entry.isDir()) {
            if (!copyTree(entry.absoluteFilePath(), target, error)) {
                return false;
            }
            continue;
        }
        QFile file(entry.absoluteFilePath());
        if (!file.copy(target)) {
            *error = QStringLiteral("%1 cannot be copied: %2")
                         .arg(entry.fileName(), file.errorString());
            return false;
        }
    }
    return true;
}

QString fileLabel(const QString &text)
{
    const QByteArray raw = text.simplified().toUtf8();
    QByteArray label(raw.size() + 1, '\0');

    kg_file_label(raw.constData(), label.data(), static_cast<size_t>(label.size()));
    return QString::fromUtf8(label.constData());
}

QString freeName(const QString &folder, const QString &name, const QStringList &endings)
{
    for (int number = 1;; number++) {
        const QString candidate =
            number == 1 ? name : QStringLiteral("%1 (%2)").arg(name).arg(number);
        const bool taken = std::any_of(endings.begin(), endings.end(), [&](const QString &ending) {
            const QFileInfo file(folder + '/' + candidate + ending);
            return file.exists() || isLink(file);
        });

        if (!taken) {
            return candidate;
        }
    }
}

} // namespace file_tools
