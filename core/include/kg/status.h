/**
 * @file status.h
 * @brief Return codes shared by every libkg function that can fail.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_STATUS_H
#define KG_STATUS_H

#ifdef __cplusplus
extern "C" {
#endif

/** 0 = success, negative = error. The values are part of the interface. */
typedef enum {
    KG_OK = 0,
    KG_ERR_ARGUMENT = -1, /**< NULL pointer or an unusable parameter        */
    KG_ERR_SIZE = -2,     /**< Input of the wrong length, or buffer too small */
    KG_ERR_FORMAT = -3,   /**< Input that does not follow the format        */
    KG_ERR_CRC = -4,      /**< Checksum does not match                      */
    KG_ERR_RANGE = -5     /**< Value outside the accepted range             */
} kg_status_t;

#ifdef __cplusplus
}
#endif

#endif /* KG_STATUS_H */
