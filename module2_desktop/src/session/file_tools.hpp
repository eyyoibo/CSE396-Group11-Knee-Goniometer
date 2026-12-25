/**
 * @file file_tools.hpp
 * @brief Working with whole folders without following links out of them.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_SESSION_FILE_TOOLS_HPP
#define KG_DESKTOP_SESSION_FILE_TOOLS_HPP

#include <QFileInfo>
#include <QString>
#include <QStringList>

namespace file_tools {

/** A symbolic link or a Windows junction. */
bool isLink(const QFileInfo &info);

/** @p path exists and, with every link resolved, is @p folder or inside it. */
bool isInside(const QString &path, const QString &folder);

/** Every file below @p folder; a link counts as one file and is not followed. */
QStringList filesBelow(const QString &folder);

/** Deletes a folder. Of a link only the link itself goes. False if something is left. */
bool removeTree(const QString &folder);

/** Copies the files below @p from into the new folder @p to, without links. */
bool copyTree(const QString &from, const QString &to, QString *error);

/** @p text as one line that is allowed in a file name (kg_file_label). */
QString fileLabel(const QString &text);

/** The first of "name", "name (2)", "name (3)" ... for which no file
 *  folder/name + ending exists for any of the @p endings. */
QString freeName(const QString &folder, const QString &name, const QStringList &endings);

} // namespace file_tools

#endif // KG_DESKTOP_SESSION_FILE_TOOLS_HPP
