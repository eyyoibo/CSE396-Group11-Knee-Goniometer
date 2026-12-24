/**
 * @file runtime_files.c
 * @brief Finds the files written by download_deps.cmake, see runtime_files.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L /* readlink */
#endif

#include "runtime_files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tool_util.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define PATH_SIZE 4096

bool kg_file_exists(const char *path)
{
    FILE *f = tool_fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    /* fopen() accepts a folder on Linux, reading from it fails */
    const bool readable = fgetc(f) != EOF || !ferror(f);
    (void)fclose(f);
    return readable;
}

/* Folder of the running program with '/' as separator; "" if unknown. */
static void program_folder(char *out, size_t size)
{
    out[0] = '\0';
#ifdef _WIN32
    wchar_t wide[PATH_SIZE];
    const DWORD n = GetModuleFileNameW(NULL, wide, PATH_SIZE);
    if (n == 0 || n >= PATH_SIZE
        || WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)size, NULL, NULL) == 0) {
        out[0] = '\0';
        return;
    }
    for (char *c = out; *c != '\0'; c++) {
        if (*c == '\\') {
            *c = '/';
        }
    }
#else
    const ssize_t n = readlink("/proc/self/exe", out, size - 1);
    out[n > 0 ? n : 0] = '\0';
#endif
    char *slash = strrchr(out, '/');
    if (slash != NULL) {
        *slash = '\0';
    }
}

/* Environment variable as UTF-8; "" if it is not set. */
static void environment(const char *name, char *out, size_t size)
{
    out[0] = '\0';
#ifdef _WIN32
    wchar_t wide_name[64], wide[PATH_SIZE];
    (void)MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, 64);
    const DWORD n = GetEnvironmentVariableW(wide_name, wide, PATH_SIZE);
    if (n == 0 || n >= PATH_SIZE
        || WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)size, NULL, NULL) == 0) {
        out[0] = '\0';
    }
#else
    const char *value = getenv(name);
    if (value != NULL && strlen(value) < size) {
        strcpy(out, value);
    }
#endif
}

static bool try_path(char *out, size_t size, const char *folder, const char *middle,
                     const char *name)
{
    const int n = snprintf(out, size, "%s%s/%s", folder, middle, name);
    return n > 0 && (size_t)n < size && kg_file_exists(out);
}

bool kg_runtime_file(const char *name, char *out, size_t size)
{
    char folder[PATH_SIZE];

    environment("KG_VISION_RUNTIME", folder, sizeof folder);
    if (folder[0] != '\0') {
        return try_path(out, size, folder, "", name);
    }
    program_folder(folder, sizeof folder);
    if (try_path(out, size, folder, "", name)) {
        return true;
    }
    for (;;) {
        if (try_path(out, size, folder, "/module3_vision/runtime", name)) {
            return true;
        }
        char *slash = strrchr(folder, '/');
        if (slash == NULL) {
            break;
        }
        *slash = '\0';
    }
    (void)snprintf(out, size, "module3_vision/runtime/%s", name);
    return false;
}
