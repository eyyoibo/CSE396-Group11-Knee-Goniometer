/**
 * @file video_quality.h
 * @brief Sharpness and brightness of the frames of a recorded video.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_VIDEO_QUALITY_H
#define KG_VIDEO_QUALITY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Measures every frame with the same method as the live pipeline.
 * @param path UTF-8 path of the video.
 * @param sharpness, brightness Receive one value per frame, at most @p capacity.
 * @return Number of frames in the video; it may be larger than @p capacity.
 */
size_t video_quality(const char *path, double *sharpness, double *brightness, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* KG_VIDEO_QUALITY_H */
