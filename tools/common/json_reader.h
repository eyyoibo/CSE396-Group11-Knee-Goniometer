/**
 * @file json_reader.h
 * @brief Reads single values out of a JSON text (the run info files).
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_JSON_READER_H
#define KG_JSON_READER_H

#include <stdbool.h>

typedef enum {
    JSON_MISSING, /**< no such key */
    JSON_NULL,
    JSON_FALSE,
    JSON_TRUE,
    JSON_NUMBER,
    JSON_STRING,
    JSON_CONTAINER /**< object or array */
} json_type;

typedef struct {
    json_type type;
    double number;
    char *text; /**< decoded string or the number as written; else NULL */
} json_value;

/** True if the whole text is one valid JSON object. */
bool json_is_object(const char *json);

/**
 * @brief Finds a value by its path of keys, e.g. "actual.driver_fps".
 * @param json A text that passed json_is_object().
 * @return The value; free it with json_free().
 */
json_value json_get(const char *json, const char *path);
void json_free(json_value *value);

#endif /* KG_JSON_READER_H */
