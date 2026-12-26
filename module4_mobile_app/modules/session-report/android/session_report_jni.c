/**
 * @file session_report_jni.c
 * @brief Connects KgReport.kt to kg_report_from_csv().
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include <jni.h>
#include <limits.h>
#include <stdlib.h>

#include "kg_report/csv_report.h"

static void throw_error(JNIEnv *env, const char *message)
{
    jclass exception = (*env)->FindClass(env, "java/lang/IllegalStateException");

    if (exception != NULL) {
        (*env)->ThrowNew(env, exception, message);
    }
}

JNIEXPORT jbyteArray JNICALL Java_expo_modules_sessionreport_KgReport_create(
    JNIEnv *env, jclass type, jint kind, jbyteArray csv, jbyteArray header)
{
    const jsize csv_length = (*env)->GetArrayLength(env, csv);
    const jsize header_length = (*env)->GetArrayLength(env, header);
    jbyte *csv_text = (*env)->GetByteArrayElements(env, csv, NULL);
    jbyte *header_text = (*env)->GetByteArrayElements(env, header, NULL);
    const char *error = "There is not enough memory for the report.";
    jbyteArray result = NULL;
    char *data = NULL;
    size_t size = 0;

    (void)type;
    if (csv_text != NULL && header_text != NULL) {
        error = kg_report_from_csv((kg_report_kind_t)kind, (const char *)csv_text,
                                   (size_t)csv_length, (const char *)header_text,
                                   (size_t)header_length, NULL, &data, &size);
    }
    if (csv_text != NULL) {
        (*env)->ReleaseByteArrayElements(env, csv, csv_text, JNI_ABORT);
    }
    if (header_text != NULL) {
        (*env)->ReleaseByteArrayElements(env, header, header_text, JNI_ABORT);
    }
    if (error == NULL && size > INT_MAX) {
        error = "The report is too large.";
    }
    if (error != NULL) {
        throw_error(env, error);
    } else {
        result = (*env)->NewByteArray(env, (jsize)size);
        if (result != NULL) { /* otherwise Java has an OutOfMemoryError */
            (*env)->SetByteArrayRegion(env, result, 0, (jsize)size, (const jbyte *)data);
        }
    }
    free(data);
    return result;
}
