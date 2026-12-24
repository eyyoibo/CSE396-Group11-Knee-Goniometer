/**
 * @file runtime_files.h
 * @brief Finds the files written by download_deps.cmake.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_RUNTIME_FILES_H
#define KG_RUNTIME_FILES_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Command that installs the files, for messages to the user. */
#define KG_DOWNLOAD_COMMAND "cmake -P module3_vision/download_deps.cmake"

/** True if @p path (UTF-8) is a file that can be opened. */
bool kg_file_exists(const char *path);

/**
 * @brief Path of a run-time file.
 *
 * Looks in the folder named by the environment variable KG_VISION_RUNTIME, next
 * to the program, and in module3_vision/runtime/ of every folder above it, so
 * programs in build/<preset>/bin find the files of their repository.
 *
 * @param out Receives the UTF-8 path; if the file was not found, the place
 *            where it was expected.
 * @return true if the file exists.
 */
bool kg_runtime_file(const char *name, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* KG_RUNTIME_FILES_H */
